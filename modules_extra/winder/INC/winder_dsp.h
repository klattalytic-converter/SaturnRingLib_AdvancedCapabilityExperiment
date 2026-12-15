/* Pre-assembled SCU DSP programs of winder. Generated, see GENERATED.txt. Do not edit by hand. */
#ifndef WINDER_DSP_H
#define WINDER_DSP_H

#include <stdint.h>

#define WINDER_PROGRAM_WORDS 251
#define WINDER2_PROGRAM_WORDS 233

static const uint32_t winder_program[WINDER_PROGRAM_WORDS] = {
0x00001d00, //                                      mov 0x0,ct1
0x84c00800, // mvi 0xc00800,mc1
0x84c00800, // mvi 0xc00800,mc1
0x84c00800, // mvi 0xc00800,mc1
0x84c00800, // mvi 0xc00800,mc1
0x00001d00, // mov 0x0,ct1
0x00075f3c, // mov mc1,a  mov 0x3c,ct3
0x28040000, // sl  mov alu,a
0x00003609, // mov all,ra0
0x00077309, // mov mc1,a  mov all,mc3
0x28041e00, // sl  mov alu,a  mov 0x0,ct2
0x00077309, // mov mc1,a  mov all,mc3
0x28041c00, // sl  mov alu,a  mov 0x0,ct0
0x00077309, // mov mc1,a  mov all,mc3
0x28041d00, // sl  mov alu,a  mov 0x0,ct1
0x00003309, // mov all,mc3
0x00021f1e, // clr a  mov 0x1e,ct3
0x00003309, // mov all,mc3
0xc0014008, // dmah2 d0,mc0,0x8
0x00001f3e, // mov 0x3e,ct3
0x00001c00, // mov 0x0,ct0
0x00001f3d, // mov 0x3d,ct3
0x0006d503, // mov m3,a  mov 0x3,pl
0x00001f3a, // mov 0x3a,ct3
0x00003309, // mov all,mc3
0x00001f3d, // mov 0x3d,ct3
0x18043603, // ad2  mov alu,a  mov m3,ra0
0x00003709, // mov all,wa0
0x00003309, // mov all,mc3
0x00001c00, // mov 0x0,ct0
0x01820000, // mov m0,p  clr a
0x18041501, // ad2  mov alu,a  mov 0x1,pl
0xd31800d0, // jmp zs,0xd0
0x00000000, // nop
0x14041e00, // sub  mov alu,a  mov 0x0,ct2
0x00023009, // clr a  mov all,mc0
0xc0014204, // dmah2 d0,mc2,0x4
0x00001c01, // mov 0x1,ct0
0x00061e14, // mov m0,a  mov 0x14,ct2
0x00003209, // mov all,mc2
0x00001f3e, // mov 0x3e,ct3
0x0006df3b, // mov m3,a  mov 0x3b,ct3
0x00003309, // mov all,mc3
0x00001e14, // mov 0x14,ct2
0x01a21d00, // mov m2,p  clr a  mov 0x0,ct1
0x10000000, // add
0xd30800c3, // jmp z,0xc3
0x00069501, // mov m2,a  mov 0x1,pl
0x14041f3b, // sub  mov alu,a  mov 0x3b,ct3
0x00023209, // clr a  mov all,mc2
0x00003603, // mov m3,ra0
0xc001410e, // dmah2 d0,mc1,0xe
0x0006d50e, // mov m3,a  mov 0xe,pl
0x10040000, // add  mov alu,a
0x00003309, // mov all,mc3
0x00001d0d, // mov 0xd,ct1
0x94000100, // mvi 0x100,pl
0x00064000, // mov m1,a
0x04000000, // and
0xd308002b, // jmp z,0x2b
0x00000000, // nop
0x00001e02, // mov 0x2,ct2
0x01968000, // mov m1,p  mov m2,a
0x14041e01, // sub  mov alu,a  mov 0x1,ct2
0xd31000bd, // jmp s,0xbd
0x00069e04, // mov m2,a  mov 0x4,ct2
0x00003209, // mov all,mc2
0x00001d00, // mov 0x0,ct1
0x00065d04, // mov m1,a  mov 0x4,ct1
0x00067209, // mov m1,a  mov all,mc2
0x00003209, // mov all,mc2
0x00001d01, // mov 0x1,ct1
0x00065d10, // mov m1,a  mov 0x10,ct1
0x00003109, // mov all,mc1
0x00001d03, // mov 0x3,ct1
0x00065d11, // mov m1,a  mov 0x11,ct1
0x00003109, // mov all,mc1
0x00001e00, // mov 0x0,ct2
0x00069d12, // mov m2,a  mov 0x12,ct1
0x00023109, // clr a  mov all,mc1
0xa8000001, // mvi 0x1,lop
0xb00000d7, // mvi 0xd7,pc
0x00064000, // mov m1,a
0x94000200, // mvi 0x200,pl
0x04000000, // and
0xd308005e, // jmp z,0x5e
0x01b20000, // mov m3,p  clr a
0x18041c04, // ad2  mov alu,a  mov 0x4,ct0
0xd2100061, // jmp ns,0x61
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00003209, // mov all,mc2
0xd0000061, // jmp 0x61
0x01b20000, // mov m3,p  clr a
0x18040000, // ad2  mov alu,a
0xd31000bd, // jmp s,0xbd
0x00001e05, // mov 0x5,ct2
0x00001d03, // mov 0x3,ct1
0x00065d07, // mov m1,a  mov 0x7,ct1
0x00067209, // mov m1,a  mov all,mc2
0x00003209, // mov all,mc2
0x00001d04, // mov 0x4,ct1
0x00065d10, // mov m1,a  mov 0x10,ct1
0x00003109, // mov all,mc1
0x00001d06, // mov 0x6,ct1
0x00065d11, // mov m1,a  mov 0x11,ct1
0x00003109, // mov all,mc1
0xa8000001, // mvi 0x1,lop
0xb00000d7, // mvi 0xd7,pc
0x00064000, // mov m1,a
0x94000200, // mvi 0x200,pl
0x04000000, // and
0xd308007a, // jmp z,0x7a
0x01b20000, // mov m3,p  clr a
0x18041c05, // ad2  mov alu,a  mov 0x5,ct0
0xd210007d, // jmp ns,0x7d
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00003209, // mov all,mc2
0xd000007d, // jmp 0x7d
0x01b20000, // mov m3,p  clr a
0x18040000, // ad2  mov alu,a
0xd31000bd, // jmp s,0xbd
0x00001e05, // mov 0x5,ct2
0x00001d06, // mov 0x6,ct1
0x00065d0a, // mov m1,a  mov 0xa,ct1
0x00067209, // mov m1,a  mov all,mc2
0x00003209, // mov all,mc2
0x00001d07, // mov 0x7,ct1
0x00065d10, // mov m1,a  mov 0x10,ct1
0x00003109, // mov all,mc1
0x00001d09, // mov 0x9,ct1
0x00065d11, // mov m1,a  mov 0x11,ct1
0x00003109, // mov all,mc1
0xa8000001, // mvi 0x1,lop
0xb00000d7, // mvi 0xd7,pc
0x00064000, // mov m1,a
0x94000200, // mvi 0x200,pl
0x04000000, // and
0xd3080096, // jmp z,0x96
0x01b20000, // mov m3,p  clr a
0x18041c06, // ad2  mov alu,a  mov 0x6,ct0
0xd2100099, // jmp ns,0x99
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00003209, // mov all,mc2
0xd0000099, // jmp 0x99
0x01b20000, // mov m3,p  clr a
0x18040000, // ad2  mov alu,a
0xd31000bd, // jmp s,0xbd
0x00001e05, // mov 0x5,ct2
0x00001d09, // mov 0x9,ct1
0x00065d01, // mov m1,a  mov 0x1,ct1
0x00067209, // mov m1,a  mov all,mc2
0x00003209, // mov all,mc2
0x00001d0a, // mov 0xa,ct1
0x00065d10, // mov m1,a  mov 0x10,ct1
0x00003109, // mov all,mc1
0x00001d00, // mov 0x0,ct1
0x00065d11, // mov m1,a  mov 0x11,ct1
0x00003109, // mov all,mc1
0xa8000001, // mvi 0x1,lop
0xb00000d7, // mvi 0xd7,pc
0x00064000, // mov m1,a
0x94000200, // mvi 0x200,pl
0x04000000, // and
0xd30800b2, // jmp z,0xb2
0x01b20000, // mov m3,p  clr a
0x18041c07, // ad2  mov alu,a  mov 0x7,ct0
0xd21000bd, // jmp ns,0xbd
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00003209, // mov all,mc2
0xd00000bd, // jmp 0xbd
0x01b20000, // mov m3,p  clr a
0x18041c03, // ad2  mov alu,a  mov 0x3,ct0
0xd31000bd, // jmp s,0xbd
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08041f1e, // or  mov alu,a  mov 0x1e,ct3
0x00023209, // clr a  mov all,mc2
0x0006d501, // mov m3,a  mov 0x1,pl
0x18040000, // ad2  mov alu,a
0x00003309, // mov all,mc3
0xd000002b, // jmp 0x2b
0x00001e03, // mov 0x3,ct2
0x00001c02, // mov 0x2,ct0
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00023209, // clr a  mov all,mc2
0xd000002b, // jmp 0x2b
0x00001e03, // mov 0x3,ct2
0xc0015201, // dmah2 mc2,d0,0x1
0x00021f3d, // clr a  mov 0x3d,ct3
0x0006d504, // mov m3,a  mov 0x4,pl
0x10040000, // add  mov alu,a
0x00003709, // mov all,wa0
0x00023309, // clr a  mov all,mc3
0x00001f3a, // mov 0x3a,ct3
0x0006d504, // mov m3,a  mov 0x4,pl
0x10040000, // add  mov alu,a
0x00003609, // mov all,ra0
0x00003309, // mov all,mc3
0xd000001d, // jmp 0x1d
0x00001f3f, // mov 0x3f,ct3
0x00003703, // mov m3,wa0
0x00001f1d, // mov 0x1d,ct3
0x8c000001, // mvi 0x1,mc3
0x00001f1d, // mov 0x1d,ct3
0xc0015302, // dmah2 mc3,d0,0x2
0xf0000000, // end
0x00001d10, // mov 0x10,ct1
0x00021e04, // clr a  mov 0x4,ct2
0x01d79f00, // mov mc1,p  mov mc2,a  mov 0x0,ct3
0x14040000, // sub  mov alu,a
0x00023309, // clr a  mov all,mc3
0x01a74000, // mov m2,p  mov mc1,a
0x14041f00, // sub  mov alu,a  mov 0x0,ct3
0x0008f409, // mov m3,y  mov all,rx
0x01021e07, // mov mul,p  clr a  mov 0x7,ct2
0x18040000, // ad2  mov alu,a
0x00023209, // clr a  mov all,mc2
0x00001e05, // mov 0x5,ct2
0x01e64000, // mov mc2,p  mov m1,a
0x14041d10, // sub  mov alu,a  mov 0x10,ct1
0x00023309, // clr a  mov all,mc3
0x01968000, // mov m1,p  mov m2,a
0x14041f00, // sub  mov alu,a  mov 0x0,ct3
0x0009f409, // mov mc3,y  mov all,rx
0x01021d0d, // mov mul,p  clr a  mov 0xd,ct1
0x18041501, // ad2  mov alu,a  mov 0x1,pl
0x00023309, // clr a  mov all,mc3
0x00065e07, // mov m1,a  mov 0x7,ct2
0x04001f01, // and  mov 0x1,ct3
0xd30800f5, // jmp z,0xf5
0x00020000, // clr a
0x01f69c00, // mov mc3,p  mov m2,a  mov 0x0,ct0
0x14041d0d, // sub  mov alu,a  mov 0xd,ct1
0x00023309, // clr a  mov all,mc3
0xd00000f8, // jmp 0xf8
0x00000000, // nop
0x01a7dc00, // mov m2,p  mov mc3,a  mov 0x0,ct0
0x14041d0d, // sub  mov alu,a  mov 0xd,ct1
0x00023309, // clr a  mov all,mc3
0xe0000000, // btm
0x00001f02, // mov 0x2,ct3
0x00000000, // nop
};

static const uint32_t winder2_program[WINDER2_PROGRAM_WORDS] = {
0x00001d00, //                                      mov 0x0,ct1
0x84c00800, // mvi 0xc00800,mc1
0x84c00800, // mvi 0xc00800,mc1
0x84c00800, // mvi 0xc00800,mc1
0x84c00800, // mvi 0xc00800,mc1
0x00001d00, // mov 0x0,ct1
0x00075f3c, // mov mc1,a  mov 0x3c,ct3
0x28040000, // sl  mov alu,a
0x00003609, // mov all,ra0
0x00077309, // mov mc1,a  mov all,mc3
0x28041e00, // sl  mov alu,a  mov 0x0,ct2
0x00077309, // mov mc1,a  mov all,mc3
0x28041c00, // sl  mov alu,a  mov 0x0,ct0
0x00077309, // mov mc1,a  mov all,mc3
0x28041d00, // sl  mov alu,a  mov 0x0,ct1
0x00003309, // mov all,mc3
0x00021f1e, // clr a  mov 0x1e,ct3
0x00003309, // mov all,mc3
0xc0014008, // dmah2 d0,mc0,0x8
0x00001f3e, // mov 0x3e,ct3
0x00003603, // mov m3,ra0
0xc001410e, // dmah2 d0,mc1,0xe
0x00001c00, // mov 0x0,ct0
0x00001f3d, // mov 0x3d,ct3
0x0006d503, // mov m3,a  mov 0x3,pl
0x18043603, // ad2  mov alu,a  mov m3,ra0
0x00003709, // mov all,wa0
0x00003309, // mov all,mc3
0x00001d0d, // mov 0xd,ct1
0x94000100, // mvi 0x100,pl
0x00064000, // mov m1,a
0x04000000, // and
0xd30800bd, // jmp z,0xbd
0x00000000, // nop
0x01820000, // mov m0,p  clr a
0x18041501, // ad2  mov alu,a  mov 0x1,pl
0xd31800bd, // jmp zs,0xbd
0x00000000, // nop
0x14041e00, // sub  mov alu,a  mov 0x0,ct2
0x00023009, // clr a  mov all,mc0
0x00001c01, // mov 0x1,ct0
0x00003a00, // mov m0,lop
0xe8000000, // lps
0x00001d0c, // mov 0xc,ct1
0xc0010204, // dma2 d0,mc2,0x4
0x00001e02, // mov 0x2,ct2
0x01968000, // mov m1,p  mov m2,a
0x14041e01, // sub  mov alu,a  mov 0x1,ct2
0xd31000af, // jmp s,0xaf
0x00069e04, // mov m2,a  mov 0x4,ct2
0x00003209, // mov all,mc2
0x00001d00, // mov 0x0,ct1
0x00065d04, // mov m1,a  mov 0x4,ct1
0x00067209, // mov m1,a  mov all,mc2
0x00003209, // mov all,mc2
0x00001d01, // mov 0x1,ct1
0x00065d10, // mov m1,a  mov 0x10,ct1
0x00003109, // mov all,mc1
0x00001d03, // mov 0x3,ct1
0x00065d11, // mov m1,a  mov 0x11,ct1
0x00003109, // mov all,mc1
0x00001e00, // mov 0x0,ct2
0x00069d12, // mov m2,a  mov 0x12,ct1
0x00023109, // clr a  mov all,mc1
0xa8000001, // mvi 0x1,lop
0xb00000c5, // mvi 0xc5,pc
0x00064000, // mov m1,a
0x94000200, // mvi 0x200,pl
0x04000000, // and
0xd308004e, // jmp z,0x4e
0x01b20000, // mov m3,p  clr a
0x18041c04, // ad2  mov alu,a  mov 0x4,ct0
0xd2100051, // jmp ns,0x51
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00003209, // mov all,mc2
0xd0000051, // jmp 0x51
0x01b20000, // mov m3,p  clr a
0x18040000, // ad2  mov alu,a
0xd31000af, // jmp s,0xaf
0x00001e05, // mov 0x5,ct2
0x00001d03, // mov 0x3,ct1
0x00065d07, // mov m1,a  mov 0x7,ct1
0x00067209, // mov m1,a  mov all,mc2
0x00003209, // mov all,mc2
0x00001d04, // mov 0x4,ct1
0x00065d10, // mov m1,a  mov 0x10,ct1
0x00003109, // mov all,mc1
0x00001d06, // mov 0x6,ct1
0x00065d11, // mov m1,a  mov 0x11,ct1
0x00003109, // mov all,mc1
0xa8000001, // mvi 0x1,lop
0xb00000c5, // mvi 0xc5,pc
0x00064000, // mov m1,a
0x94000200, // mvi 0x200,pl
0x04000000, // and
0xd308006a, // jmp z,0x6a
0x01b20000, // mov m3,p  clr a
0x18041c05, // ad2  mov alu,a  mov 0x5,ct0
0xd210006d, // jmp ns,0x6d
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00003209, // mov all,mc2
0xd000006d, // jmp 0x6d
0x01b20000, // mov m3,p  clr a
0x18040000, // ad2  mov alu,a
0xd31000af, // jmp s,0xaf
0x00001e05, // mov 0x5,ct2
0x00001d06, // mov 0x6,ct1
0x00065d0a, // mov m1,a  mov 0xa,ct1
0x00067209, // mov m1,a  mov all,mc2
0x00003209, // mov all,mc2
0x00001d07, // mov 0x7,ct1
0x00065d10, // mov m1,a  mov 0x10,ct1
0x00003109, // mov all,mc1
0x00001d09, // mov 0x9,ct1
0x00065d11, // mov m1,a  mov 0x11,ct1
0x00003109, // mov all,mc1
0xa8000001, // mvi 0x1,lop
0xb00000c5, // mvi 0xc5,pc
0x00064000, // mov m1,a
0x94000200, // mvi 0x200,pl
0x04000000, // and
0xd3080086, // jmp z,0x86
0x01b20000, // mov m3,p  clr a
0x18041c06, // ad2  mov alu,a  mov 0x6,ct0
0xd2100089, // jmp ns,0x89
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00003209, // mov all,mc2
0xd0000089, // jmp 0x89
0x01b20000, // mov m3,p  clr a
0x18040000, // ad2  mov alu,a
0xd31000af, // jmp s,0xaf
0x00001e05, // mov 0x5,ct2
0x00001d09, // mov 0x9,ct1
0x00065d01, // mov m1,a  mov 0x1,ct1
0x00067209, // mov m1,a  mov all,mc2
0x00003209, // mov all,mc2
0x00001d0a, // mov 0xa,ct1
0x00065d10, // mov m1,a  mov 0x10,ct1
0x00003109, // mov all,mc1
0x00001d00, // mov 0x0,ct1
0x00065d11, // mov m1,a  mov 0x11,ct1
0x00003109, // mov all,mc1
0xa8000001, // mvi 0x1,lop
0xb00000c5, // mvi 0xc5,pc
0x00064000, // mov m1,a
0x94000200, // mvi 0x200,pl
0x04000000, // and
0xd30800a2, // jmp z,0xa2
0x01b20000, // mov m3,p  clr a
0x18041c07, // ad2  mov alu,a  mov 0x7,ct0
0xd21000af, // jmp ns,0xaf
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00003209, // mov all,mc2
0xd00000af, // jmp 0xaf
0x01b20000, // mov m3,p  clr a
0x18041c03, // ad2  mov alu,a  mov 0x3,ct0
0xd31000af, // jmp s,0xaf
0x00001e03, // mov 0x3,ct2
0x01868000, // mov m0,p  mov m2,a
0x08041f1e, // or  mov alu,a  mov 0x1e,ct3
0x00023209, // clr a  mov all,mc2
0x00001e03, // mov 0x3,ct2
0xc0015201, // dmah2 mc2,d0,0x1
0x0006d501, // mov m3,a  mov 0x1,pl
0x18040000, // ad2  mov alu,a
0x00003309, // mov all,mc3
0xd00000b6, // jmp 0xb6
0x00001e03, // mov 0x3,ct2
0x00001c02, // mov 0x2,ct0
0x01868000, // mov m0,p  mov m2,a
0x08040000, // or  mov alu,a
0x00023209, // clr a  mov all,mc2
0x00001e03, // mov 0x3,ct2
0xc0015201, // dmah2 mc2,d0,0x1
0x00021f3d, // clr a  mov 0x3d,ct3
0x0006d504, // mov m3,a  mov 0x4,pl
0x10040000, // add  mov alu,a
0x00003709, // mov all,wa0
0x00023309, // clr a  mov all,mc3
0xd0000022, // jmp 0x22
0x00001c00, // mov 0x0,ct0
0x00001f3f, // mov 0x3f,ct3
0x00003703, // mov m3,wa0
0x00001f1d, // mov 0x1d,ct3
0x8c000001, // mvi 0x1,mc3
0x00001f1d, // mov 0x1d,ct3
0xc0015302, // dmah2 mc3,d0,0x2
0xf0000000, // end
0x00000000, // nop
0x00001d10, // mov 0x10,ct1
0x00021e04, // clr a  mov 0x4,ct2
0x01d79f00, // mov mc1,p  mov mc2,a  mov 0x0,ct3
0x14040000, // sub  mov alu,a
0x00023309, // clr a  mov all,mc3
0x01a74000, // mov m2,p  mov mc1,a
0x14041f00, // sub  mov alu,a  mov 0x0,ct3
0x0008f409, // mov m3,y  mov all,rx
0x01021e07, // mov mul,p  clr a  mov 0x7,ct2
0x18040000, // ad2  mov alu,a
0x00023209, // clr a  mov all,mc2
0x00001e05, // mov 0x5,ct2
0x01e64000, // mov mc2,p  mov m1,a
0x14041d10, // sub  mov alu,a  mov 0x10,ct1
0x00023309, // clr a  mov all,mc3
0x01968000, // mov m1,p  mov m2,a
0x14041f00, // sub  mov alu,a  mov 0x0,ct3
0x0009f409, // mov mc3,y  mov all,rx
0x01021d0d, // mov mul,p  clr a  mov 0xd,ct1
0x18041501, // ad2  mov alu,a  mov 0x1,pl
0x00023309, // clr a  mov all,mc3
0x00065e07, // mov m1,a  mov 0x7,ct2
0x04001f01, // and  mov 0x1,ct3
0xd30800e3, // jmp z,0xe3
0x00020000, // clr a
0x01f69c00, // mov mc3,p  mov m2,a  mov 0x0,ct0
0x14041d0d, // sub  mov alu,a  mov 0xd,ct1
0x00023309, // clr a  mov all,mc3
0xd00000e6, // jmp 0xe6
0x00000000, // nop
0x01a7dc00, // mov m2,p  mov mc3,a  mov 0x0,ct0
0x14041d0d, // sub  mov alu,a  mov 0xd,ct1
0x00023309, // clr a  mov all,mc3
0xe0000000, // btm
0x00001f02, // mov 0x2,ct3
0x00000000, // nop
};

#endif
