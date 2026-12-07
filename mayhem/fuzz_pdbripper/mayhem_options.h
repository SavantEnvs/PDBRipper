// Maps one byte onto pdbripperc's command-line options, in main_console.cpp's precedence order.
#pragma once
#include "qwinpdb.h"

static inline void mayhem_apply_options(unsigned char b, QWinPDB::HANDLE_OPTIONS *o)
{
    o->bShowComments = b & 0x01;  // -c
    o->bFixTypes = b & 0x02;      // -f
    o->bAddAlignment = b & 0x04;  // -l
    switch ((b >> 3) & 3) {       // -s / -a
        case 1: o->fixOffsets = QWinPDB::FO_STRUCTSANDUNIONS; break;
        case 2: o->fixOffsets = QWinPDB::FO_ALL; break;
        default: o->fixOffsets = QWinPDB::FO_NO; break;
    }
    switch ((b >> 5) & 3) {  // -i / -n / -d
        case 1: o->sortType = QWinPDB::ST_ID; break;
        case 2: o->sortType = QWinPDB::ST_NAME; break;
        case 3: o->sortType = QWinPDB::ST_DEP; break;
        default: o->sortType = QWinPDB::ST_NO; break;
    }
    o->exportType = (b & 0x80) ? QWinPDB::ET_XNTSV : QWinPDB::ET_CPLUSPLUS;  // -x / -p
}
