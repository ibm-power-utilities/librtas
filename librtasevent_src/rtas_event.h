/**
 * @file rtas_event.h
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
 * @author Nathan Fontenot <nfont@austin.ibm.com>
 */

#ifndef RTAS_EVENT_H
#define RTAS_EVENT_H

#include <endian.h>

#define PRNT_FMT        "%-20s%08x"
#define PRNT_FMT_L      PRNT_FMT"    "
#define PRNT_FMT_R      PRNT_FMT"\n"
#define PRNT_FMT_2      PRNT_FMT_L PRNT_FMT_R
#define PRNT_FMT_ADDR   "%-20s%08x%08x\n"

/*
 * Symbols shared between source files of the library but not part of its
 * API: keep them out of the shared object's exported symbols.
 */
#define RTAS_INTERNAL __attribute__((visibility("hidden")))

RTAS_INTERNAL void rtas_copy(void *, struct rtas_event *, uint32_t);

/* parse routines */
RTAS_INTERNAL void parse_rtas_date(struct rtas_date *, struct rtas_date_raw);
RTAS_INTERNAL void parse_rtas_time(struct rtas_time *, struct rtas_time_raw);
RTAS_INTERNAL void parse_v6_hdr(struct rtas_v6_hdr *, struct rtas_v6_hdr_raw *);

RTAS_INTERNAL int parse_priv_hdr_scn(struct rtas_event *);
RTAS_INTERNAL int parse_usr_hdr_scn(struct rtas_event *);
RTAS_INTERNAL int parse_epow_scn(struct rtas_event *);
RTAS_INTERNAL int parse_io_scn(struct rtas_event *);
RTAS_INTERNAL int parse_dump_scn(struct rtas_event *);
RTAS_INTERNAL int parse_lri_scn(struct rtas_event *);
RTAS_INTERNAL int parse_mt_scn(struct rtas_event *);
RTAS_INTERNAL int parse_src_scn(struct rtas_event *);

RTAS_INTERNAL int parse_cpu_scn(struct rtas_event *);
RTAS_INTERNAL int parse_ibm_diag_scn(struct rtas_event *);
RTAS_INTERNAL int parse_mem_scn(struct rtas_event *);
RTAS_INTERNAL int parse_post_scn(struct rtas_event *);
RTAS_INTERNAL int parse_sp_scn(struct rtas_event *);
RTAS_INTERNAL int parse_vend_errlog_scn(struct rtas_event *);
RTAS_INTERNAL int parse_generic_v6_scn(struct rtas_event *);
RTAS_INTERNAL void parse_mtms(struct rtas_event *, struct rtas_mtms *);
RTAS_INTERNAL int parse_hotplug_scn(struct rtas_event *);

/* print routines */
RTAS_INTERNAL int print_re_hdr_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_exthdr_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_epow_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_io_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_cpu_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_ibm_diag_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_mem_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_post_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_ibmsp_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_vend_errlog_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_priv_hdr_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_usr_hdr_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_dump_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_lri_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_mt_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_src_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_generic_scn(struct scn_header *, int);
RTAS_INTERNAL int print_re_hotplug_scn(struct scn_header *, int);

RTAS_INTERNAL int print_mtms(struct rtas_mtms *);

RTAS_INTERNAL __attribute__ ((format (printf, 1, 2)))
int print_scn_title(char *, ...);
RTAS_INTERNAL int print_v6_hdr(char *, struct rtas_v6_hdr *, int);
RTAS_INTERNAL int print_raw_data(char *, int);
RTAS_INTERNAL __attribute__ ((format (printf, 1, 2)))
int rtas_print(char *fmt, ...);
RTAS_INTERNAL struct scn_header * get_re_scn(struct rtas_event *, int);
RTAS_INTERNAL void add_re_scn(struct rtas_event *, void *, int);
RTAS_INTERNAL int re_scn_id(struct rtas_v6_hdr_raw *);

#endif /* RTAS_EVENT_H */
