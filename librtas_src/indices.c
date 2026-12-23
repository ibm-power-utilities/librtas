// SPDX-License-Identifier: LGPL-2.1-or-later

// Support for accessing IBM Power systems indices (indicator and sensor)
// data via /dev/papr-indices or the legacy rtas() syscalls.

#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <inttypes.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <linux/unistd.h>
#include <linux/types.h>
#include <sys/syscall.h>
#include <sys/ioctl.h>
#include <sys/stat.h>

#include "internal.h"
#include "librtas.h"
#include "papr-indices.h"

static const char indices_devpath[] = "/dev/papr-indices";

/*
 * ibm,get-dynamic-sensor-state through the rtas() syscall, see
 * rtas_get_dynamic_sensor()
 */
static int get_dynamic_sensor_fallback(int sensor, void *loc_code, int *state)
{
	uint32_t loc_pa = 0;
	void *locbuf;
	uint32_t size;
	__be32 be_state;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	size = be32toh(*(uint32_t *)loc_code) + sizeof(uint32_t);

	rc = rtas_get_rmo_buffer(size, &locbuf, &loc_pa);
	if (rc)
		return rc;

	memcpy(locbuf, loc_code, size);

	rc = rtas_call("ibm,get-dynamic-sensor-state", 2, 2,
		       htobe32(sensor), htobe32(loc_pa), &status, &be_state);

	(void) rtas_free_rmo_buffer(locbuf, loc_pa, size);

	*state = be32toh(be_state);

	dbg("(%d, %s, %p) = %d, %d\n", sensor, (char *)loc_code, state,
	    rc ? rc : status, *state);
	return rc ? rc : status;
}

/*
 * ibm,set-dynamic-indicator through the rtas() syscall, see
 * rtas_set_dynamic_indicator()
 */
static int set_dynamic_indicator_fallback(int indicator, int new_value,
					  void *loc_code)
{
	uint32_t loc_pa = 0;
	void *locbuf;
	uint32_t size;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	size = be32toh(*(uint32_t *)loc_code) + sizeof(uint32_t);

	rc = rtas_get_rmo_buffer(size, &locbuf, &loc_pa);
	if (rc)
		return rc;

	memcpy(locbuf, loc_code, size);

	rc = rtas_call("ibm,set-dynamic-indicator", 3, 1, htobe32(indicator),
		       htobe32(new_value), htobe32(loc_pa), &status);

	(void) rtas_free_rmo_buffer(locbuf, loc_pa, size);

	dbg("(%d, %d, %s) = %d\n", indicator, new_value, (char *)loc_code,
	    rc ? rc : status);
	return rc ? rc : status;
}

/* ibm,get-indices through the rtas() syscall, see rtas_get_indices() */
static int get_indices_fallback(int is_sensor, int type, char *workarea,
				size_t size, int start, int *next)
{
	uint32_t kernbuf_pa;
	__be32 be_next;
	void *kernbuf;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_get_rmo_buffer(size, &kernbuf, &kernbuf_pa);
	if (rc)
		return rc;

	rc = rtas_call("ibm,get-indices", 5, 2, htobe32(is_sensor),
		       htobe32(type), htobe32(kernbuf_pa), htobe32(size),
		       htobe32(start), &status, &be_next);

	if (rc == 0)
		memcpy(workarea, kernbuf, size);

	(void)rtas_free_rmo_buffer(kernbuf, kernbuf_pa, size);

	*next = be32toh(be_next);

	dbg("(%d, %d, %p, %zu, %d, %p) = %d, %d\n", is_sensor, type, workarea,
	     size, start, next, rc ? rc : status, *next);
	return rc ? rc : status;
}

static int get_indices_fd_new(int is_sensor, int type)
{
	struct papr_indices_io_block buf = {};
	const int fd = open(indices_devpath, O_WRONLY);
	int devfd = -1;

	if (fd < 0)
		return -1;

	buf.indices.is_sensor = is_sensor;
	buf.indices.indice_type = type;
	devfd = ioctl(fd, PAPR_INDICES_IOC_GET, &buf);
	close(fd);

	return devfd;
}

static int get_indices_chardev(int is_sensor, int type, char *workarea,
				size_t size, int start, int *next)
{
	int fd, rtas_status = 0;
	ssize_t res;

	if (size != RTAS_GET_INDICES_BUF_SIZE) {
		dbg("Invalid buffer size %zu expects %d\n",
				size, RTAS_GET_INDICES_BUF_SIZE);
		return -EINVAL;
	}

	fd = (start == 1) ? get_indices_fd_new(is_sensor, type)
				: (int)start;
	/*
	 * Ensure we return a fd > 0 in seq_next.
	 */
	if (fd == 1) {
		int newfd = dup(fd);
		close(fd);
		fd = newfd;
	}

	if (fd < 0)
		return -3; /* Synthesize ibm,get-vpd "parameter error" */

	res = read(fd, workarea, size);
	if (res < 0) {
		/* Synthesize ibm,get-platfrom-dump "hardware error" */
		rtas_status = -1;
		close(fd);
	} else if (res == 0) {
		/*
		 * read() returns 0 at the end of read
		 * So reset the first 32 bit value (number of indices)
		 * in the buffer which tells no data available to the
		 * caller of rtas_get_indices().
		 */
		*(uint32_t *)workarea = 0;
		rtas_status = 0; /* Done with sequence, no more data */
		close(fd);
		if (next)
			*next = 1;
	} else {
		rtas_status = 1; /* More data available, call again */
		if (next)
			*next = fd;
	}

	return rtas_status;
}

/*
 * Only to be used when converting an actual error from a syscall.
 */
static int chardev_backconvert_errno(int saved_errno)
{
	const struct {
		int linux_errno;
		int rtas_status;
	} map[] = {
#define errno_to_status(e, s) { .linux_errno = (e), .rtas_status = (s), }
		errno_to_status(EINVAL,     -9999),
		errno_to_status(EPERM,      -9002),
		errno_to_status(EOPNOTSUPP,    -3),
		errno_to_status(EIO,           -1),
		errno_to_status(EFAULT,        -1),
#undef errno_to_status
	};

	for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i)
		if (map[i].linux_errno == saved_errno)
			return map[i].rtas_status;
	return -1;
}

static int dynamic_common_io_setup(unsigned long ioctalval,
				void *loc_code,
				struct papr_indices_io_block *buf)
{
	size_t length;
	char *loc_str;
	int fd, ret = -EINVAL;

	fd = open(indices_devpath, O_RDWR);
	if (fd < 0) {
		/*
		 * Should not be here. May be /dev/papr-indices removed
		 */
		return -1;
	}

	length = be32toh(*(uint32_t *)loc_code);

	if (length < 1) {
		dbg("Invalid length(%zu) of location code string\n", length);
		goto out;
	}

	loc_str = (char *)((char *)loc_code + sizeof(uint32_t));
	if (strlen(loc_str) != (length - 1)) {
		dbg("location code string length is not matched with the passed length(%zu)\n", length);
		goto out;
	}

	memcpy(&buf->dynamic_param.location_code_str, loc_str, length);

	ret = ioctl(fd, ioctalval, buf);
	if (ret != 0)
		ret = chardev_backconvert_errno(errno);
out:
	close(fd);
	return ret;
}

static int get_dynamic_sensor_chardev(int sensor, void *loc_code, int *state)
{
	struct papr_indices_io_block buf = {};
	int ret;

	buf.dynamic_param.token = sensor;
	ret = dynamic_common_io_setup(PAPR_DYNAMIC_SENSOR_IOC_GET,
				loc_code, &buf);
	if (ret != 0)
		return ret;

	*state = buf.dynamic_param.state;

	return 0;
}

static int set_dynamic_indicator_chardev(int indicator, int new_value,
					void *loc_code)
{
	struct papr_indices_io_block buf = {};
	int ret;

	buf.dynamic_param.token = indicator;
	buf.dynamic_param.state = new_value;
	ret = dynamic_common_io_setup(PAPR_DYNAMIC_INDICATOR_IOC_SET,
					loc_code, &buf);

	return ret;
}

static bool indices_can_use_chardev(void)
{
	struct stat statbuf;

	if (stat(indices_devpath, &statbuf))
		return false;

	if (!S_ISCHR(statbuf.st_mode))
		return false;

	if (close(open(indices_devpath, O_RDONLY)))
		return false;

	return true;
}

static int (*get_indices_fn)(int is_sensor, int type, char *workarea,
				size_t size, int start, int *next);
static int (*get_dynamic_sensor_fn)(int sensor, void *loc_code, int *state);
static int (*set_dynamic_indicator_fn)(int indicator, int new_value,
				void *loc_code);

static void indices_fn_setup(void)
{
	const bool use_chardev = indices_can_use_chardev();

	get_indices_fn = use_chardev ?
		get_indices_chardev : get_indices_fallback;
	get_dynamic_sensor_fn = use_chardev ?
		get_dynamic_sensor_chardev : get_dynamic_sensor_fallback;
	set_dynamic_indicator_fn = use_chardev ?
		set_dynamic_indicator_chardev : set_dynamic_indicator_fallback;

}

static pthread_once_t indices_fn_setup_once = PTHREAD_ONCE_INIT;

/**
 * rtas_get_indices
 * @brief Interface to the ibm,get-indices rtas call
 *
 * Retrieve the list of sensor or indicator indices of a given type, along
 * with their location codes. The complete list may take several calls to
 * retrieve. The first call must pass a @a start value of 1. While the call
 * returns 1 (more data available), pass the value returned in @a next as
 * @a start on the following call. A new sequence must not be interleaved
 * with an unfinished sequence for a different type.
 *
 * On success the work area holds the raw RTAS data: a 32-bit count of the
 * indices returned, followed by that many sets of (32-bit index, 32-bit
 * location code length including NULs, NULL terminated location code padded
 * to a 4 byte boundary). The data is big-endian; librtas performs no endian
 * conversion of the buffer contents, so that is left to the caller.
 *
 * The /dev/papr-indices character device is used when it is available,
 * otherwise the call is made through the legacy rtas() syscall. With the
 * character device @a size must be 4096 bytes.
 *
 * @param is_sensor 1 to retrieve sensor indices, 0 for indicator indices
 * @param type indicator or sensor type token (for example 9006)
 * @param workarea buffer to return the index data in
 * @param size size of @a workarea in bytes
 * @param start starting number, 1 for the first call, then the value
 *        returned in @a next by the previous call
 * @param next reference to return the starting number to use on the next
 *        call when more data is available; must not be NULL
 * @return 0 on success with no more data, 1 on success with more data
 *         available, !0 otherwise (a librtas error or an RTAS status)
 */
int rtas_get_indices(int is_sensor, int type, char *workarea, size_t size,
			int start, int *next)
{
	pthread_once(&indices_fn_setup_once, indices_fn_setup);
	return get_indices_fn(is_sensor, type, workarea, size,
				start, next);
}

/**
 * rtas_get_dynamic_sensor
 * @brief Interface to the ibm,get-dynamic-sensor-state rtas call
 *
 * Retrieve the state of a sensor that is identified by its location code
 * instead of an index. On success the variable referenced by @a state
 * contains the state of the sensor.
 *
 * The /dev/papr-indices character device is used when it is available,
 * otherwise the call is made through the legacy rtas() syscall.
 *
 * @param sensor sensor type token
 * @param loc_code location code of the sensor, a 32-bit big-endian length
 *        (including the terminating NUL) followed by the NULL terminated
 *        location code string
 * @param state reference to return the sensor state in
 * @return 0 on success, !0 otherwise (a librtas error or an RTAS status)
 */
int rtas_get_dynamic_sensor(int sensor, void *loc_code, int *state)
{
	pthread_once(&indices_fn_setup_once, indices_fn_setup);
	return get_dynamic_sensor_fn(sensor, loc_code, state);
}

/**
 * rtas_set_dynamic_indicator
 * @brief Interface to the ibm,set-dynamic-indicator rtas call
 *
 * Set the state of an indicator that is identified by its location code
 * instead of an index.
 *
 * The /dev/papr-indices character device is used when it is available,
 * otherwise the call is made through the legacy rtas() syscall.
 *
 * @param indicator indicator type token
 * @param new_value state to set the indicator to
 * @param loc_code location code of the indicator, a 32-bit big-endian length
 *        (including the terminating NUL) followed by the NULL terminated
 *        location code string
 * @return 0 on success, !0 otherwise (a librtas error or an RTAS status)
 */
int rtas_set_dynamic_indicator(int indicator, int new_value, void *loc_code)
{
	pthread_once(&indices_fn_setup_once, indices_fn_setup);
	return set_dynamic_indicator_fn(indicator, new_value, loc_code);
}
