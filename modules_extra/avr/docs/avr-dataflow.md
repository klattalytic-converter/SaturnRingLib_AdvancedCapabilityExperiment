# libavr data flow

```
 SH-2 (master)                         SCSP                                   68K
 -------------                         ----                                   ---
 avrInit
   SNDOFF (slSoundOffWait)
   MEM4MB, clear MPRO, park
   clear sound RAM, vectors, 68K program,
   ring parameters -> 0x614..0x61B
   SNDON (slSoundOnWait) -------------------------------------------------->  _start: vectors, SCILV,
   sentinel program, seed ring[1]                                             timers far, poll ring[0]
   unpark ----------------------------> DSP writes ring[DEC], clears
                                        ring[DEC+1]; ring[0] != 0 after
                                        the sample with DEC = 0 ----------->  sees ring[0] != 0:
                                                                              clear pending, Timer A
                                                                              every 8 samples,
   wait DEC_SYNCED <------------------------------------------------------  DEC_SYNCED = 1
   park, clear ring, geometry program                                         Timer A ISR:
                                                                              DEC counter -= 8
 avrUploadStream: x, y, z -> input regions (main ring, lower half)

 avrBegin
   Timer B irq off, COEF = matrices, ring[CONST] = 256, DONE = 0, TARGET = 1
   MADRS = region top + head start - (DEC counter - 8)   (DSP still parked)
   mask SH-2 interrupts
   spin until the next Timer A tick (retry if it came during the MADRS writes)
   unpark ----------------------------> each sample: every stream reads
   Timer B = slen + 15 samples,         x, y, z at MADRS + DEC, writes
   Timer B irq on, unmask               x', y', z' at MADRS + DEC
   (SH-2 free)                          (DEC - 1 per sample)
                                        Timer B expires ------------------>  Timer B ISR: RBC = parking,
                                                                              DONE = 1
 avrWait
   wait DONE <-------------------------------------------------------------
   copy output regions -> outXyz (SCU DMA level 0 or CPU), purge cache lines
```

Each stream has 3 input and 3 output regions of `slen` words plus a 64-word gap. MADRS point at the top
element; the DSP's DEC counts down, so one batch walks every region from its top element to element 0.
The head start (up to 14 samples) and the run-on until the park (up to about 47 samples) fall into the
gaps. The w = 1.0 constant sits at a fixed word 64 words below the output half and is read with TABLE = 1.

Sound RAM map: see README.md.
