/**
 * @file syscall_calls.c
 *
 * Provide user space rtas functions that go through the RTAS system call.
 *
 * Copyright (C) 2005 IBM Corporation
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 *
 * @author John Rose <johnrose@us.ibm.com>
 */

#include <stdarg.h>
#include <string.h>
#include <errno.h>
#include <inttypes.h>
#include <sys/syscall.h>
#include <linux/unistd.h>
#include <linux/types.h>
#include "internal.h"
#include "librtas.h"

int dbg_lvl = 0;
static uint64_t rtas_timeout_ms;

/**
 * sanity_check
 * @brief validate the caller credentials and rtas interface
 *
 * @return 0 for success, !o on failure
 */
int sanity_check(void)
{
	if (geteuid() != (uid_t)0)
		return RTAS_PERM;

	if (!interface_exists())
		return RTAS_KERNEL_INT;

	return 0;
}

/**
 * handle_delay
 * @brief sleep for the specified delay time
 *
 * @param status
 * @param elapsed
 * @retval 0 if the status isn't delay-related
 * @retval CALL_AGAIN if the status is delay related
 * @retval RTAS_TIMEOUT if the requested timeout has been exceeded
 */
__attribute__((visibility("hidden")))
unsigned int handle_delay(int status, uint64_t * elapsed)
{
	int order = status - EXTENDED_DELAY_MIN;
	unsigned long ms = 0;
	uint64_t remaining;

	if (status >= EXTENDED_DELAY_MIN && status <= EXTENDED_DELAY_MAX) {
		/* Extended Delay */
		for (ms = 1; order > 0; order--)
			ms = ms * 10;
	} else if (status == RC_BUSY) {
		/* Retry */
		return CALL_AGAIN;
	} else {
		/* Not a delay return code */
		return 0;
	}

	if (rtas_timeout_ms) {
		if (*elapsed >= rtas_timeout_ms)
			return RTAS_TIMEOUT;

		remaining = rtas_timeout_ms - *elapsed;
		if (ms > remaining)
			ms = remaining;
	}
	*elapsed += ms;

	dbg("Return status %d, delaying for %lu ms\n", status, ms);
	usleep(ms * 1000);
	return CALL_AGAIN;
}

/**
 * display_rtas_buf
 * @brief Dump the contents of the rtas call buffer
 *
 * @param args
 * @param after
 */
static void display_rtas_buf(struct rtas_args *args, int after)
{
	int i, ninputs, nret;

	if (dbg_lvl < 2)
		return;

	ninputs = be32toh(args->ninputs);
	nret = be32toh(args->nret);

	/* It doesn't make sense to byte swap the input and return arguments
	 * as we don't know here what they really mean (it could be a 64 bit
	 * value split accross two 32 bit arguments). Printing them as hex
	 * values is enough for debugging purposes.
	 */
	if (!after) {
		printf("RTAS call args.token = %u\n", be32toh(args->token));
		printf("RTAS call args.ninputs = %d\n", ninputs);
		printf("RTAS call args.nret = %d\n", nret);
		for (i = 0; i < ninputs; i++)
			printf("RTAS call input[%d] = 0x%x (BE)\n", i,
			       args->args[i]);
	} else {
		for (i = ninputs; i < ninputs + nret; i++)
			printf("RTAS call output[%d] = 0x%x (BE)\n",
			       i - ninputs, args->args[i]);
	}
}

#if defined(__powerpc__) || defined(__powerpc64__)
/*
 * When targeting any variant of powerpc we expect SYS_rtas to be
 * defined.
 */
static int rtas_syscall(struct rtas_args *args)
{
	return syscall(SYS_rtas, args);
}
#else /* __powerpc__ || __powerpc64__ */
/*
 * For non-powerpc targets (which we allow for the sake of build
 * coverage), always use an invalid syscall number.
 */
static int rtas_syscall(struct rtas_args *args)
{
	return syscall(-1, args);
}
#endif /* __powerpc__ || __powerpc64__ */

/**
 * rtas_call
 * @brief Perform the actual  system call for the rtas call
 *
 * Variable argument list consists of inputs followed by
 * pointers to outputs.
 *
 * @param delay_handling nonzero to retry busy and extended delay statuses
 * @param token RTAS token of the call
 * @param ninputs number of inputs
 * @param nrets number of return variables
 * @param ap variable arguments, inputs followed by pointers to outputs
 * @return 0 on success, !0 otherwise
 */
static int _rtas_call(int delay_handling, int token, int ninputs,
		      int nrets, va_list *ap)
{
	struct rtas_args args;
	rtas_arg_t *rets[MAX_ARGS];
	uint64_t elapsed = 0;
	int i, rc;

	args.token = htobe32(token);
	args.ninputs = htobe32(ninputs);
	args.nret = htobe32(nrets);

	for (i = 0; i < ninputs; i++)
		args.args[i] = (rtas_arg_t) va_arg(*ap, unsigned long);

	for (i = 0; i < nrets; i++)
		rets[i] = (rtas_arg_t *) va_arg(*ap, unsigned long);

	display_rtas_buf(&args, 0);

	do {
		rc = rtas_syscall(&args);
		if (!delay_handling || (rc < 0))
			break;

		rc = handle_delay(be32toh(args.args[ninputs]), &elapsed);
	} while (rc == CALL_AGAIN);

	if (rc != 0) {
		dbg("RTAS syscall failure, errno=%d\n", errno);
		return RTAS_IO_ASSERT;
	}

	display_rtas_buf(&args, 1);

	/* Assign rets */
	if (nrets) {
		/* All RTAS calls return a status in rets[0] */
		*(rets[0]) = be32toh(args.args[ninputs]);

		for (i = 1; i < nrets; i++)
			*(rets[i]) = args.args[ninputs + i];
	}

	return 0;
}

__attribute__((visibility("hidden")))
int rtas_call_no_delay(const char *name, int ninputs, int nrets, ...)
{
	va_list ap;
	int rc, token;

	token = rtas_token(name);
	if (token < 0)
		return token;

	va_start(ap, nrets);
	rc = _rtas_call(0, token, ninputs, nrets, &ap);
	va_end(ap);

	return rc;
}

__attribute__((visibility("hidden")))
int rtas_call(const char *name, int ninputs, int nrets, ...)
{
	va_list ap;
	int rc, token;

	token = rtas_token(name);
	if (token < 0)
		return token;

	va_start(ap, nrets);
	rc = _rtas_call(1, token, ninputs, nrets, &ap);
	va_end(ap);

	return rc;
}

/**
 * rtas_activate_firmware
 * @brief Interface for ibm,activate-firmware rtas call
 *
 * @return 0 on success, !0 on failure
 */
int rtas_activate_firmware(void)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("ibm,activate-firmware", 0, 1, &status);

	dbg("() = %d\n", rc ? rc : status);
	return rc ? rc : status;
}

#define CFG_RC_DONE 0
#define CFG_RC_MEM 5

/**
 * rtas_cfg_connector
 * @brief Interface for ibm,configure-connector rtas call
 *
 * The configuration of a connector takes several calls. On the first call
 * the work area is initialized with the DRC index of the connector, and on
 * each following call it is passed back unmodified from the previous
 * return. Busy and extended delay statuses are handled internally.
 *
 * @param workarea work area of WORK_AREA_SIZE (4096) bytes, in/out
 * @retval 0 configuration complete
 * @retval 1 next sibling, call again
 * @retval 2 next child, call again
 * @retval 3 next property, call again
 * @retval 4 previous parent, call again
 * @retval -1 hardware error
 * @retval -9001 the DR entity cannot be supported in this system
 * @retval -9002 the DR entity cannot be supported in this connector
 * @retval -9003 the connector is unusable, available for exchange or
 *     available for recovery
 * @retval RTAS_TIMEOUT the timeout set by rtas_delay_timeout() was exceeded
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_cfg_connector(char *workarea)
{
	uint32_t workarea_pa;
	uint32_t extent_pa = 0;
	uint64_t elapsed = 0;
	void *kernbuf;
	void *extent;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_get_rmo_buffer(WORK_AREA_SIZE, &kernbuf, &workarea_pa);
	if (rc)
		return rc;

	memcpy(kernbuf, workarea, WORK_AREA_SIZE);

	do {
		rc = rtas_call_no_delay("ibm,configure-connector", 2, 1,
					htobe32(workarea_pa),
					htobe32(extent_pa), &status);
		if (rc < 0)
			break;

		if ((rc == 0) && (status == CFG_RC_MEM)) {
			rc = rtas_get_rmo_buffer(WORK_AREA_SIZE, &extent,
						 &extent_pa);
			if (rc < 0)
				break;

			continue;
		}

		rc = handle_delay(status, &elapsed);
	} while (rc == CALL_AGAIN);

	if (rc == 0)
		memcpy(workarea, kernbuf, WORK_AREA_SIZE);

	(void)rtas_free_rmo_buffer(kernbuf, workarea_pa, WORK_AREA_SIZE);

	if (extent_pa)
		(void)rtas_free_rmo_buffer(extent, extent_pa, WORK_AREA_SIZE);

	dbg("(%p) = %d\n", workarea, rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_delay_timeout
 * @brief Set the maximum time librtas retries busy and extended delay statuses
 *
 * When an RTAS call returns a busy or extended delay status librtas
 * delays and calls again. This sets the maximum total time spent doing
 * so for a single librtas call. When the time is exceeded the call
 * returns RTAS_TIMEOUT. By default there is no limit.
 *
 * @param timeout_ms maximum total delay in milli-seconds, 0 for no limit
 * @return 0 on success, !0 otherwise
 */
int rtas_delay_timeout(uint64_t timeout_ms)
{
	int rc;

	rc = sanity_check();
	if (rc)
		return rc;

	rtas_timeout_ms = timeout_ms;

	return 0;
}

/**
 * rtas_display_char
 * @brief Interface for display-character rtas call
 *
 * @param c character to display
 * @retval 0 on success
 * @retval -1 hardware error
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_display_char(char c)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("display-character", 1, 1,
		       htobe32((unsigned char)c), &status);

	dbg("(%d) = %d\n", c, rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_display_msg
 * @brief Interface for ibm,display-message rtas call
 *
 * @param buf message to display
 * @return 0 on success, !0 otherwise
 */
int rtas_display_msg(char *buf)
{
	uint32_t kernbuf_pa;
	void *kernbuf;
	int str_len;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	str_len = strlen(buf);

	rc = rtas_get_rmo_buffer(str_len, &kernbuf, &kernbuf_pa);
	if (rc)
		return rc;

	strcpy(kernbuf, buf);

	rc = rtas_call("ibm,display-message", 1, 1, htobe32(kernbuf_pa),
		       &status);
	(void)rtas_free_rmo_buffer(kernbuf, kernbuf_pa, str_len);

	dbg("(%p) = %d\n", buf, rc ? rc : status);
	return rc ? rc : status;
}

#define ERRINJCT_BUF_SIZE 1024

/**
 * rtas_errinjct
 * @brief Interface to the ibm,errinjct rtas call
 *
 * @param etoken token of the error injection class
 * @param otoken open token returned by rtas_errinjct_open()
 * @param workarea buffer of 1024 bytes holding the error specific arguments,
 *	in/out
 * @retval 0 on success
 * @retval -1 hardware error
 * @retval -3 argument error
 * @retval -4 the facility is not open, or was not opened by the caller
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_errinjct(int etoken, int otoken, char *workarea)
{
	uint32_t kernbuf_pa;
	void *kernbuf;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_get_rmo_buffer(ERRINJCT_BUF_SIZE, &kernbuf, &kernbuf_pa);
	if (rc)
		return rc;

	memcpy(kernbuf, workarea, ERRINJCT_BUF_SIZE);

	rc = rtas_call("ibm,errinjct", 3, 1, htobe32(etoken), htobe32(otoken),
		       htobe32(kernbuf_pa), &status);

	if (rc == 0)
		memcpy(workarea, kernbuf, ERRINJCT_BUF_SIZE);

	(void)rtas_free_rmo_buffer(kernbuf, kernbuf_pa, ERRINJCT_BUF_SIZE);

	dbg("(%d, %d, %p) = %d\n", etoken, otoken, workarea, rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_errinjct_close
 * @brief Interface to close the ibm,errinjct facility
 *
 * @param otoken open token returned by rtas_errinjct_open()
 * @retval 0 on success
 * @retval -1 hardware error
 * @retval -4 the facility is not open, or was not opened by the caller
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_errinjct_close(int otoken)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("ibm,close-errinjct", 1, 1, htobe32(otoken), &status);

	dbg("(%d) = %d\n", otoken, rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_errinjct_open
 * @brief Interface to open the ibm,errinjct facility
 *
 * This call will set the value referenced by otoken to the open token
 * for the ibm,errinjct facility
 *
 * @param otoken assigned the open token to pass to rtas_errinjct() and
 *	rtas_errinjct_close()
 * @retval 0 on success
 * @retval -1 hardware error
 * @retval -4 the facility is already open
 * @retval -5 error injection is not enabled
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_errinjct_open(int *otoken)
{
	__be32 be_status;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	/*
	 * Unlike other RTAS calls, here first output parameter is otoken,
	 * not status. rtas_call converts otoken to host endianess. We
	 * have to convert status parameter.
	 */
	rc = rtas_call("ibm,open-errinjct", 0, 2, otoken, &be_status);
	status = be32toh(be_status);

	dbg("(%p) = %d, %d\n", otoken, rc ? rc : status, *otoken);
	return rc ? rc : status;
}

/**
 * rtas_get_config_addr_info2
 * @brief Interface to ibm,get-config-addr-info2 rtas call
 *
 * On successful completion the info value is returned.
 *
 * @param config_addr configuration address, with the register fields set
 *	to 0
 * @param phb_id unit ID of the PHB the configuration address belongs to
 * @param func 0 to get the PE configuration address, or 1 to query the
 *	shared PE state
 * @param info assigned the result. For a func of 0 it is the PE
 *	configuration address. For a func of 1 it is 0 if config_addr is not
 *	in a PE, 1 if the PE is not shared or 2 if the PE is shared.
 * @retval 0 on success
 * @retval -3 parameter error
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_get_config_addr_info2(uint32_t config_addr, uint64_t phb_id,
			       uint32_t func, uint32_t *info)
{
	__be32 be_info;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("ibm,get-config-addr-info2", 4, 2, htobe32(config_addr),
		       htobe32(BITS32_HI(phb_id)), htobe32(BITS32_LO(phb_id)),
		       htobe32(func), &status, &be_info);

	*info = be32toh(be_info);

	dbg("(0x%x, 0x%"PRIx64", %u) = %d, 0x%x\n", config_addr, phb_id, func,
	    rc ? rc : status, *info);
	return rc ? rc : status;
}

/**
 * rtas_get_power_level
 * @brief Interface to the get-power-level rtas call
 *
 * On success this routine will set the variable referenced by the level
 * parameter to the power level
 *
 * @param powerdomain token identifying the power domain, as found in the
 *	OF device tree
 * @param level reference to the power level variable. A level of 100 is
 *	full power and 0 is off.
 * @retval 0 on success
 * @retval -1 hardware error
 * @retval -3 the current level cannot be determined
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_get_power_level(int powerdomain, int *level)
{
	__be32 be_level;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("get-power-level", 1, 2, htobe32(powerdomain),
		       &status, &be_level);

	*level = be32toh(be_level);

	dbg("(%d, %p) = %d, %d\n", powerdomain, level, rc ? rc : status,
	    *level);
	return rc ? rc : status;
}

/**
 * rtas_get_sensor
 * @brief Interface to the get-sensor-state rtas call
 *
 * On successful completion the state parameter will reference the current
 * state of the sensor
 *
 * @param sensor sensor type token (see the "Defined Sensors" table in
 *	PAPR)
 * @param index index of the sensor of that type
 * @param state reference to state variable
 * @return 0 on success, !0 otherwise
 */
int rtas_get_sensor(int sensor, int index, int *state)
{
	__be32 be_state;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("get-sensor-state", 2, 2, htobe32(sensor),
		       htobe32(index), &status, &be_state);

	*state = be32toh(be_state);

	dbg("(%d, %d, %p) = %d, %d\n", sensor, index, state, rc ? rc : status,
	    *state);
	return rc ? rc : status;
}

/**
 * rtas_get_time
 * @brief Interface to get-time-of-day rtas call
 *
 * On successful completion all of the parameters will be filled with
 * their respective values for the current time of day.
 *
 * @param year assigned the year
 * @param month assigned the month, 1-12
 * @param day assigned the day of the month, 1-31
 * @param hour assigned the hour, 0-23
 * @param min assigned the minute, 0-59
 * @param sec assigned the second, 0-59
 * @param nsec assigned the nanoseconds, 0-999999999
 * @retval 0 on success
 * @retval -1 hardware error
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_get_time(uint32_t *year, uint32_t *month, uint32_t *day,
		  uint32_t *hour, uint32_t *min, uint32_t *sec, uint32_t *nsec)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("get-time-of-day", 0, 8, &status, year, month, day,
		       hour, min, sec, nsec);

	*year = be32toh(*year);
	*month = be32toh(*month);
	*day = be32toh(*day);
	*hour = be32toh(*hour);
	*min = be32toh(*min);
	*sec = be32toh(*sec);
	*nsec = be32toh(*nsec);

	dbg("() = %d, %u, %u, %u, %u, %u, %u, %u\n", rc ? rc : status, *year,
	    *month, *day, *hour, *min, *sec, *nsec);
	return rc ? rc : status;
}

/**
 * rtas_lpar_perftools
 * @brief Interface to the ibm,lpar-perftools rtas call
 *
 * @param subfunc subfunction to perform. The only subfunction defined by
 *	PAPR is 1, convert a hypervisor instruction address to a method name.
 * @param workarea work area, in/out. For subfunction 1 it holds the
 *	address to convert on entry, and the offset from the start of the
 *	function followed by the NUL-terminated name on return.
 * @param length size of workarea in bytes
 * @param sequence 1 on the first call, otherwise the seq_next value
 *	returned by the previous call
 * @param seq_next assigned the value to pass as sequence on the next call,
 *	or 1 if no more calls are required
 * @retval 0 on success
 * @retval -1 hardware error
 * @retval -3 parameter error
 * @retval -5 the work area was too small
 * @retval -9002 the partition is not authorized to perform the function
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_lpar_perftools(int subfunc, char *workarea, unsigned int length,
			unsigned int sequence, unsigned int *seq_next)
{
	uint64_t elapsed = 0;
	uint32_t kernbuf_pa;
	void *kernbuf;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_get_rmo_buffer(length, &kernbuf, &kernbuf_pa);
	if (rc)
		return rc;

	memcpy(kernbuf, workarea, length);

	*seq_next = htobe32(sequence);
	do {
		sequence = *seq_next;
		rc = rtas_call_no_delay("ibm,lpar-perftools", 5, 2,
					htobe32(subfunc), 0,
					htobe32(kernbuf_pa), htobe32(length),
					sequence, &status, seq_next);
		if (rc < 0)
			break;

		rc = handle_delay(status, &elapsed);
	} while (rc == CALL_AGAIN);

	if (rc == 0)
		memcpy(workarea, kernbuf, length);

	(void)rtas_free_rmo_buffer(kernbuf, kernbuf_pa, length);

	*seq_next = be32toh(*seq_next);

	dbg("(%d, %p, %u, %u, %p) = %d, %u\n", subfunc, workarea,
	    length, sequence, seq_next, rc ? rc : status, *seq_next);
	return rc ? rc : status;
}

/**
 * rtas_read_slot_reset
 * @brief Interface to the ibm,read-slot-reset-state rtas call
 *
 * @param cfg_addr configuration address of slot to read
 * @param phbid PHB ID of the slot to read
 * @param state reference to variable to return the PE reset state in:
 *	0 reset deactivated and not stopped, 1 reset activated, 2 MMIO and
 *	DMA stopped, 4 DMA stopped, 5 PE unavailable
 * @param eeh reference to variable to return the EEH capability in:
 *	0 if EEH is not supported for cfg_addr, 1 if it is
 * @retval 0 on success
 * @retval -3 parameter error
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_read_slot_reset(uint32_t cfg_addr, uint64_t phbid, int *state,
			 int *eeh)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("ibm,read-slot-reset-state", 3, 3, htobe32(cfg_addr),
		       htobe32(BITS32_HI(phbid)), htobe32(BITS32_LO(phbid)),
		       &status, state, eeh);

	*state = be32toh(*state);
	*eeh = be32toh(*eeh);

	dbg("(0x%x, 0x%"PRIx64", %p, %p) = %d, %d, %d\n", cfg_addr, phbid, state,
	     eeh, rc ? rc : status, *state, *eeh);
	return rc ? rc : status;
}

/**
 * rtas_scan_log_dump
 * @brief Interface to the ibm,scan-log-dump rtas call
 *
 * @param buffer in/out buffer for the call, which holds the scan log dump
 *	on return
 * @param length size of buffer
 * @return 0 on success, !0 otherwise
 */
int rtas_scan_log_dump(void *buffer, size_t length)
{
	uint32_t kernbuf_pa;
	void *kernbuf;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_get_rmo_buffer(length, &kernbuf, &kernbuf_pa);
	if (rc)
		return rc;

	memcpy(kernbuf, buffer, length);
	rc = rtas_call("ibm,scan-log-dump", 2, 1, htobe32(kernbuf_pa),
		       htobe32(length), &status);

	if (rc == 0)
		memcpy(buffer, kernbuf, length);

	(void)rtas_free_rmo_buffer(kernbuf, kernbuf_pa, length);

	dbg("(%p, %zu) = %d\n", buffer, length, rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_set_debug
 * @brief Interface to set librtas debug level
 *
 * @param level debug level to set to
 * @return 0 on success, !0 otherwise
 */
int rtas_set_debug(int level)
{
	dbg_lvl = level;
	return 0;
}

/**
 * rtas_set_eeh_option
 * @brief Interface to the ibm,set-eeh-option rtas call
 *
 * @param cfg_addr configuration address for slot to set eeh option on
 * @param phbid PHB ID for slot to set option on
 * @param function 0 to disable EEH, 1 to enable EEH, 2 to release the PE
 *	for load/store operations, 3 to release the PE for DMA operations,
 *	4 to enable the EEH io-event interrupt, 5 to disable it
 * @retval 0 on success
 * @retval -1 hardware error
 * @retval -3 parameter error
 * @retval -7 unexpected state change
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_set_eeh_option(uint32_t cfg_addr, uint64_t phbid, int function)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("ibm,set-eeh-option", 4, 1, htobe32(cfg_addr),
		       htobe32(BITS32_HI(phbid)), htobe32(BITS32_LO(phbid)),
		       htobe32(function), &status);

	dbg("(0x%x, 0x%"PRIx64", %d) = %d\n", cfg_addr, phbid, function,
	     rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_set_indicator
 * @brief Interface to the set-indicator rtas call
 *
 * @param indicator indicator type token (see the "Defined Indicators"
 *	table in PAPR)
 * @param index index of the indicator of that type
 * @param new_value value to set the indicator to
 * @return 0 on success, !0 otherwise
 */
int rtas_set_indicator(int indicator, int index, int new_value)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("set-indicator", 3, 1, htobe32(indicator),
		       htobe32(index), htobe32(new_value), &status);

	dbg("(%d, %d, %d) = %d\n", indicator, index, new_value,
	    rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_set_power_level
 * @brief Interface to the set-power-level rtas call
 *
 * @param powerdomain token identifying the power domain, as found in the
 *	OF device tree
 * @param level power level to set to, 100 for full power or 0 for off
 * @param setlevel assigned the power level that was actually set
 * @retval 0 on success
 * @retval -1 hardware error
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_set_power_level(int powerdomain, int level, int *setlevel)
{
	__be32 be_setlevel;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("set-power-level", 2, 2, htobe32(powerdomain),
		       htobe32(level), &status, &be_setlevel);

	*setlevel = be32toh(be_setlevel);

	dbg("(%d, %d, %p) = %d, %d\n", powerdomain, level, setlevel,
	    rc ? rc : status, *setlevel);
	return rc ? rc : status;
}

/**
 * rtas_set_poweron_time
 * @brief interface to the set-time-for-power-on rtas call
 *
 * @param year year to power on
 * @param month month to power on
 * @param day day to power on
 * @param hour hour to power on
 * @param min minute to power on
 * @param sec second to power on
 * @param nsec nano-second to power on
 * @return 0 on success, !0 otherwise
 */
int rtas_set_poweron_time(uint32_t year, uint32_t month, uint32_t day,
			  uint32_t hour, uint32_t min, uint32_t sec,
			  uint32_t nsec)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("set-time-for-power-on", 7, 1, htobe32(year),
		       htobe32(month), htobe32(day), htobe32(hour),
		       htobe32(min), htobe32(sec), htobe32(nsec), &status);

	dbg("(%u, %u, %u, %u, %u, %u, %u) = %d\n", year, month, day, hour,
	    min, sec, nsec, rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_set_time
 * @brief Interface to the set-time-of-day rtas call
 *
 * @param year year to set time to
 * @param month month to set time to
 * @param day day to set time to
 * @param hour hour to set time to
 * @param min minute to set time to
 * @param sec second to set time to
 * @param nsec nano-second to set time to
 * @return 0 on success, !0 otherwise
 */
int rtas_set_time(uint32_t year, uint32_t month, uint32_t day, uint32_t hour,
		  uint32_t min, uint32_t sec, uint32_t nsec)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("set-time-of-day", 7, 1, htobe32(year), htobe32(month),
		       htobe32(day), htobe32(hour), htobe32(min),
		       htobe32(sec), htobe32(nsec), &status);

	dbg("(%u, %u, %u, %u, %u, %u, %u) = %d\n", year, month, day, hour,
	    min, sec, nsec, rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_suspend_me
 * @brief Interface for ibm,suspend-me rtas call
 *
 * Suspends the partition. The call returns when the partition resumes.
 *
 * @param streamid VASI stream ID of the migration session. It is not
 *	an argument of the PAPR call; it is consumed by the kernel's RTAS
 *	system call handler.
 * @retval 0 the partition was suspended and has resumed
 * @retval 9000 the suspension was aborted
 * @retval -1 hardware error
 * @retval -9004 the partition is not suspendable
 * @retval -9005 multiple processor threads are active
 * @retval -9006 there are outstanding COP operations
 * @retval other another librtas error
 */
int rtas_suspend_me(uint64_t streamid)
{
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_call("ibm,suspend-me", 2, 1, htobe32(BITS32_HI(streamid)),
		       htobe32(BITS32_LO(streamid)), &status);

	dbg("() = %d\n", rc ? rc : status);
	return rc ? rc : status;
}

/**
 * rtas_update_nodes
 * @brief Interface for ibm,update-nodes rtas call
 *
 * Reports the device tree nodes that changed. When 1 is returned there
 * are more updates to report: call again with the work area unmodified
 * from the previous return.
 *
 * @param workarea work area of WORK_AREA_SIZE (4096) bytes, in/out. On
 *	the first call for a scope its first 16 bytes are zero (see PAPR for
 *	the format used by the device reconfiguration scope).
 * @param scope the set of changes to report: 1 for partition migration or
 *	hibernation, 2 for firmware activation, 3 for device reconfiguration,
 *	or a negative value for a platform resource reassignment or
 *	micro-checkpoint fail-over event
 * @retval 0 on success
 * @retval 1 more nodes were updated, call again
 * @retval -1 hardware error
 * @retval -3 parameter error
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_update_nodes(char *workarea, unsigned int scope)
{
	uint32_t workarea_pa;
	void *kernbuf;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_get_rmo_buffer(WORK_AREA_SIZE, &kernbuf, &workarea_pa);
	if (rc)
		return rc;

	memcpy(kernbuf, workarea, WORK_AREA_SIZE);

	rc = rtas_call("ibm,update-nodes", 2, 1, htobe32(workarea_pa),
		       htobe32(scope), &status);

	if (rc == 0)
		memcpy(workarea, kernbuf, WORK_AREA_SIZE);

	(void)rtas_free_rmo_buffer(kernbuf, workarea_pa, WORK_AREA_SIZE);

	dbg("(%p) %u = %d\n", workarea, scope, rc ? rc : status);
	return rc ? rc : status;
}

 /**
 * rtas_update_properties
 * @brief Interface for ibm,update-properties rtas call
 *
 * Reports the properties that changed for one node. When 1 is returned
 * there are more updates to report: call again with the work area
 * unmodified from the previous return.
 *
 * @param workarea work area of WORK_AREA_SIZE (4096) bytes, in/out. On
 *	the first call for a node it holds the phandle of the node followed
 *	by zeroes.
 * @param scope the set of changes to report, as for rtas_update_nodes()
 * @retval 0 on success
 * @retval 1 more properties were updated, call again
 * @retval -1 hardware error
 * @retval -3 parameter error
 * @retval other another librtas error such as RTAS_PERM
 */
int rtas_update_properties(char *workarea, unsigned int scope)
{
	uint32_t workarea_pa;
	void *kernbuf;
	int rc, status;

	rc = sanity_check();
	if (rc)
		return rc;

	rc = rtas_get_rmo_buffer(WORK_AREA_SIZE, &kernbuf, &workarea_pa);
	if (rc)
		return rc;

	memcpy(kernbuf, workarea, WORK_AREA_SIZE);

	rc = rtas_call("ibm,update-properties", 2, 1, htobe32(workarea_pa),
		       htobe32(scope), &status);

	if (rc == 0)
		memcpy(workarea, kernbuf, WORK_AREA_SIZE);

	(void)rtas_free_rmo_buffer(kernbuf, workarea_pa, WORK_AREA_SIZE);

	dbg("(%p) %u = %d\n", workarea, scope, rc ? rc : status);
	return rc ? rc : status;
}
