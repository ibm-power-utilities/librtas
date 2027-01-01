/*
 * Parse tests for librtasevent.
 *
 * The events below are hand built from the PAPR error log format, one
 * comment per field, not captured from a machine. Every multi-byte value
 * is big endian, as in a real event, so the buffers are the same on every
 * host. The expected text output is a regression snapshot of what the
 * library prints today, reviewed by hand against the field values.
 */
#include <librtasevent.h>
#include <errno.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cmocka.h>

/*
 * A version 6 event: private and user headers, a primary SRC section with
 * one FRU call-out that has an FRU Identity substructure, and a machine
 * type section. 264 bytes: the 8 byte event header plus 256 bytes of
 * extended log.
 */
static const unsigned char v6_event[] = {
	/* Event header (8) */
	0x06,			/* version 6 */
	0x84,			/* severity 4 (error), extended log present */
	0x00,			/* initiator and target unknown */
	0xe0,			/* type 224, platform error */
	0x00, 0x00, 0x01, 0x00,	/* extended log length 256 */

	/* Extended header (12) */
	0x80, 0x00, 0x00, 0x00,	/* valid */
	0x0a, 0x1e, 0x2d, 0x05,	/* time 0a:1e:2d.05 */
	0x20, 0x26, 0x12, 0x31,	/* date 2026-12-31 (BCD) */

	'I', 'B', 'M', 0x00,

	/* Private header (48) */
	'P', 'H', 0x00, 0x30, 0x01, 0x00, 0x10, 0x00,
	0x20, 0x26, 0x12, 0x31,	/* creation date */
	0x0a, 0x1e, 0x2d, 0x05,	/* creation time */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,	/* commit */
	'H', 0x00, 0x00, 0x04,	/* creator hypervisor, 4 sections */
	0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x01,	/* creator subsystem id, high */
	0x00, 0x00, 0x00, 0x02,	/* creator subsystem id, low */
	0x50, 0x00, 0x00, 0x01,	/* platform log id */
	0x50, 0x00, 0x00, 0x02,	/* log entry id */

	/* User header (24) */
	'U', 'H', 0x00, 0x18, 0x01, 0x00, 0x10, 0x00,
	0x10,			/* subsystem id, processor */
	0x00,			/* event data */
	0x20,			/* event severity */
	0x01,			/* event type, information only */
	0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x80, 0x00,	/* action, service action required */
	0x00, 0x00, 0x00, 0x00,

	/* Primary SRC section (140) */
	'P', 'S', 0x00, 0x8c, 0x02, 0x00, 0x10, 0x00,
	0x02,			/* SRC version */
	0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,	/* has subsection */
	0x00, 0x00, 0x00, 0x02,	/* extended reference code words 2-9 */
	0x00, 0x00, 0x00, 0x03,
	0x00, 0x00, 0x00, 0x04,
	0x00, 0x00, 0x00, 0x05,
	0x00, 0x00, 0x00, 0x06,
	0x00, 0x00, 0x00, 0x07,
	0x00, 0x00, 0x00, 0x08,
	0x00, 0x00, 0x00, 0x09,
	'B', '1', '5', '1', '7', '2', '0', '1',	/* primary reference code */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0xc0, 0x00, 0x00, 0x0f,	/* subsection: 15 words */
	/* FRU call-out (56) */
	0x38,			/* length */
	0x18,			/* type 1, identity substructure */
	'H',			/* high priority */
	0x18,			/* location code length 24 */
	'U', '7', '8', 'C', '0', '.', '0', '0',
	'1', '.', 'A', 'B', 'C', '1', '2', '3',
	'4', '-', 'P', '1', '-', 'C', '5', 0x00,
	/* FRU identity substructure (28) */
	'I', 'D', 0x1c,
	0x1d,			/* hardware FRU, part, CCIN and serial */
	'0', '3', 'N', '7', '6', '5', '5', 0x00,	/* part number */
	'2', 'B', '4', 'B',	/* CCIN */
	'Y', 'L', '1', '0', 'U', 'F', '0', '1', '2', '3', '4', '5',

	/* Machine type section (28) */
	'M', 'T', 0x00, 0x1c, 0x01, 0x00, 0x10, 0x00,
	'9', '1', '1', '7', '-', 'M', 'M', 'A',
	'0', '6', 'A', '1', '2', '3', '4', 0x00,
	0x00, 0x00, 0x00, 0x00,
};

/* A version 3 event without an extended log: only the 8 byte header. */
static const unsigned char plain_event[] = {
	0x03,			/* version 3 */
	0x40,			/* severity 2 (warning), no extended log */
	0x12,			/* initiator CPU, target PCI */
	0x01,			/* type 1, retry */
	0x00, 0x00, 0x00, 0x00,	/* extended log length 0 */
};

static const char v6_event_text[] =
	"==== RTAS Event Dump Begin ==========================================\n"
	"Version:            00000006    Severity:           00000004 (Error)\n"
	"Disposition:        00000000 (Fully Recovered)\n"
	"Extended:           00000001    Log Length:         00000100\n"
	"Initiator           00000000 (Unknown)\n"
	"Target              00000000 (Unknown)\n"
	"Type                000000e0 (Platform Error)\n"
	"Status:            \n"
	"\n"
	"==== Private Header =================================================\n"
	"Section ID:               PH    Section Length:     00000030\n"
	"Version:            00000001    Sub_type:           00000000\n"
	"Component ID:       00001000\n"
	"Date:               31 Dec 2026\n"
	"Time:               a:1e:2d:5\n"
	"Creator ID:         PHyp (H).\n"
	"Section Count:      00000004\n"
	"Creator Subsystem Version: 0000000100000002.\n"
	"Platform Log ID:    50000001    Log Entry ID:       50000002\n"
	"\n"
	"==== User Header ====================================================\n"
	"Section ID:               UH    Section Length:     00000018\n"
	"Version:            00000001    Sub_type:           00000000\n"
	"Component ID:       00001000\n"
	"Subsystem ID:       00000010 (Processor, including internal cache)\n"
	"Event Data          00000000\n"
	"\n"
	"Event Type:         00000001\n"
	"Miscellaneous, informational only.\n"
	"\n"
	"Event Severity:     00000020\n"
	"Predictive error, general.\n"
	"\n"
	"Action Flag:        00008000 Service Action Required.\n"
	"\n"
	"==== Primary SRC Section ============================================\n"
	"Section ID:               PS    Section Length:     0000008c\n"
	"Version:            00000002    Sub_type:           00000000\n"
	"Component ID:       00001000\n"
	"SRC Version:        00000002    Subsections:        00000001\n"
	"\n"
	"Platform Data:\n"
	"0x0000:  01000000 000000                         [.......         ]\n"
	"\n"
	"Extended Reference Codes:\n"
	"2: 00000002  3: 00000003  4: 00000004  5: 00000005\n"
	"6: 00000006  7: 00000007  8: 00000008  9: 00000009\n"
	"\n"
	"Primary Reference Code: \"B1517201\"\n"
	"Service processor failure\n"
	"Sub-Section ID:     000000c0    Platform Data:      00000000\n"
	"Length:             0000000f\n"
	"\n"
	"==== FRU Section (1) ================================================\n"
	"Length:             00000038    Call-Out Type:      00000001\n"
	"Fru ID Included:    Yes         Fru Subscns:        No      \n"
	"Priority:           H - High priority and mandatory call-out.\n"
	"Loc Code Length:    00000018\n"
	"Location Code:      U78C0.001.ABC1234-P1-C5\n"
	"\n"
	"==== FRU ID Section =================================================\n"
	"ID:                 ID          Flags:              0000001d\n"
	"Length:             0000001c\n"
	"Failing Component:  00000010 (\"normal\" hardware FRU)\n"
	"FRU Stocking Part:  03N7655\n"
	"CCIN:               2B4B\n"
	"Serial Number:      YL10UF012345\n"
	"\n"
	"==== Machine Type ===================================================\n"
	"Section ID:               MT    Section Length:     0000001c\n"
	"Version:            00000001    Sub_type:           00000000\n"
	"Component ID:       00001000\n"
	"Model/Type:         9117-MMA (tttt-mmm)\n"
	"Serial Number:      06A1234\n"
	"\n"
	"==== RTAS Event Dump End ============================================\n";

_Static_assert(sizeof(v6_event) == 264, "8 byte header + 256 byte log");

/*
 * Copy a fixture into a heap block of exactly its size, so that a parser
 * read past the end is caught by AddressSanitizer or valgrind.
 */
static char *dup_exact(const unsigned char *src, size_t len)
{
	char *buf = malloc(len);

	assert_non_null(buf);
	memcpy(buf, src, len);
	return buf;
}

static char *print_to_string(struct rtas_event *re, int verbosity)
{
	char *out = NULL;
	size_t outlen = 0;
	FILE *f = open_memstream(&out, &outlen);

	assert_non_null(f);
	assert_true(rtas_print_event(f, re, verbosity) > 0);
	assert_int_equal(fclose(f), 0);
	return out;
}

static void test_v6_sections(void **state)
{
	char *buf = dup_exact(v6_event, sizeof(v6_event));
	struct rtas_event *re = parse_rtas_event(buf, sizeof(v6_event));
	struct rtas_event_hdr *hdr;
	struct rtas_priv_hdr_scn *priv;
	struct rtas_usr_hdr_scn *usr;
	struct rtas_src_scn *src;
	struct rtas_fru_scn *fru;
	struct rtas_fru_id_scn *id;
	struct rtas_mt_scn *mt;

	assert_non_null(re);

	hdr = rtas_get_event_hdr_scn(re);
	assert_non_null(hdr);
	assert_int_equal(hdr->version, 6);
	assert_int_equal(hdr->severity, 4);
	assert_int_equal(hdr->extended, 1);
	assert_int_equal(hdr->type, 0xe0);
	assert_int_equal(hdr->ext_log_length, 256);

	priv = rtas_get_priv_hdr_scn(re);
	assert_non_null(priv);
	assert_int_equal(priv->v6hdr.length, 0x30);
	assert_int_equal(priv->v6hdr.creator_comp_id, 0x1000);
	assert_int_equal(priv->date.year, 0x2026);
	assert_int_equal(priv->date.month, 0x12);
	assert_int_equal(priv->date.day, 0x31);
	assert_int_equal(priv->creator_id, 'H');
	assert_int_equal(priv->scn_count, 4);
	assert_int_equal(priv->creator_subid_hi, 1);
	assert_int_equal(priv->creator_subid_lo, 2);
	assert_int_equal(priv->plid, 0x50000001);
	assert_int_equal(priv->log_entry_id, 0x50000002);

	usr = rtas_get_usr_hdr_scn(re);
	assert_non_null(usr);
	assert_int_equal(usr->subsystem_id, 0x10);
	assert_int_equal(usr->event_severity, 0x20);
	assert_int_equal(usr->event_type, 0x01);
	assert_int_equal(usr->action, 0x8000);

	src = rtas_get_src_scn(re);
	assert_non_null(src);
	assert_int_equal(src->v6hdr.length, 0x8c);
	assert_int_equal(src->version, 2);
	assert_int_equal(src->ext_refcode2, 2);
	assert_int_equal(src->ext_refcode9, 9);
	assert_string_equal(src->primary_refcode, "B1517201");
	assert_int_equal(src->subscn_id, 0xc0);
	assert_int_equal(src->subscn_length, 15);

	fru = src->fru_scns;
	assert_non_null(fru);
	assert_null(fru->next);
	assert_int_equal(fru->length, 56);
	assert_int_equal(fru->type, 1);
	assert_int_equal(fru->fru_id_included, 1);
	assert_int_equal(fru->priority, 'H');
	assert_int_equal(fru->loc_code_length, 24);
	assert_string_equal(fru->loc_code, "U78C0.001.ABC1234-P1-C5");

	id = (struct rtas_fru_id_scn *)fru->subscns;
	assert_non_null(id);
	assert_null(id->fruhdr.next);
	assert_memory_equal(id->fruhdr.id, "ID", 2);
	assert_int_equal(id->fruhdr.length, 28);
	assert_int_equal(id->fruhdr.flags, 0x1d);
	assert_string_equal(id->part_no, "03N7655");
	assert_string_equal(id->ccin, "2B4B");
	assert_string_equal(id->serial_no, "YL10UF012345");

	mt = rtas_get_mt_scn(re);
	assert_non_null(mt);
	assert_string_equal(mt->mtms.model, "9117-MMA");
	assert_string_equal(mt->mtms.serial_no, "06A1234");

	assert_int_equal(cleanup_rtas_event(re), 0);
	free(buf);
}

static void test_v6_print(void **state)
{
	char *buf = dup_exact(v6_event, sizeof(v6_event));
	struct rtas_event *re = parse_rtas_event(buf, sizeof(v6_event));
	char *out;

	assert_non_null(re);
	out = print_to_string(re, 2);
	assert_string_equal(out, v6_event_text);
	free(out);
	cleanup_rtas_event(re);
	free(buf);
}

static void test_plain_event(void **state)
{
	char *buf = dup_exact(plain_event, sizeof(plain_event));
	struct rtas_event *re = parse_rtas_event(buf, sizeof(plain_event));
	struct rtas_event_hdr *hdr;

	assert_non_null(re);
	hdr = rtas_get_event_hdr_scn(re);
	assert_non_null(hdr);
	assert_int_equal(hdr->version, 3);
	assert_int_equal(hdr->severity, 2);
	assert_int_equal(hdr->extended, 0);
	assert_int_equal(hdr->initiator, 1);
	assert_int_equal(hdr->target, 2);
	assert_int_equal(hdr->type, 1);
	assert_null(rtas_get_event_exthdr_scn(re));
	assert_null(rtas_get_src_scn(re));

	assert_int_equal(cleanup_rtas_event(re), 0);
	free(buf);
}

static void test_truncated_buffer(void **state)
{
	size_t len = sizeof(v6_event) - 1;
	char *buf = dup_exact(v6_event, len);

	/* The header promises more bytes than the caller supplied. */
	assert_null(parse_rtas_event(buf, len));
	free(buf);
}

static void test_missing_ibm_marker(void **state)
{
	char *buf = dup_exact(v6_event, sizeof(v6_event));

	buf[20] = 'X';		/* "IBM" -> "XBM" */
	errno = 0;
	assert_null(parse_rtas_event(buf, sizeof(v6_event)));
	assert_int_equal(errno, EFAULT);
	free(buf);
}

static void test_null_event(void **state)
{
	errno = 0;
	assert_null(rtas_get_src_scn(NULL));
	assert_int_equal(errno, EFAULT);
	assert_int_equal(cleanup_rtas_event(NULL), 0);
}

int main(void)
{
	const struct CMUnitTest tests[] = {
		cmocka_unit_test(test_v6_sections),
		cmocka_unit_test(test_v6_print),
		cmocka_unit_test(test_plain_event),
		cmocka_unit_test(test_truncated_buffer),
		cmocka_unit_test(test_missing_ibm_marker),
		cmocka_unit_test(test_null_event),
	};

	return cmocka_run_group_tests(tests, NULL, NULL);
}
