/**
 * @file apustream.c
 * @brief apustream: upload of the stock receiver (the rest is apustream.asm)
 */

#include <snes/apu.h>
#include <snes/apustream.h>

/* The stock receiver image (apustream.asm incbins apustream_recv.spc700.bin). */
extern u8 apustream_recv[], apustream_recv_end[];

u16 apuStreamLoadReceiver(void)
{
    if (apuWaitBoot())
        return 1;
    if (apuUpload(apustream_recv, APUSTREAM_RECEIVER_ADDR,
                  /* two labels of one asm section, not two objects */
                  /* cppcheck-suppress [comparePointers,subtractPointers] */
                  (u16)(apustream_recv_end - apustream_recv)))
        return 2;
    if (apuExecute(APUSTREAM_RECEIVER_ADDR))
        return 4;
    return 0;
}
