# libcopro SH-2 / CD-Block protocol (host side)

Derived from `src/copro.c`, the only code here that talks to the CD-Block. The SH-1 side
(`data/COPRO.ENC`) has no source in this folder, so the diagram stops at the command interface.
Hex numbers are CD-Block commands, written into the high byte of CR1.

Each command runs the same way: wait for HIRQ.CMOK, mask interrupts, clear CMOK and the flag to
wait for, write CR1..CR4 (writing CR4 starts the command), wait for CMOK, read CR1..CR4, then
unmask. A status byte of 0xFF (reject) or one with bit 7 set (wait) counts as refused.

```mermaid
sequenceDiagram
    participant H as SH-2 (libcopro)
    participant C as CD-Block SH-1 (stock firmware + COPRO.ENC)

    Note over H,C: copro_init
    H->>C: AD identify
    alt answered with "DOSE" in CR3:CR4, protocol >= 2
        C-->>H: CR1 low = protocol, CR2 = activations
    else rejected (stock firmware)
        H->>C: 93 0001 (switch the extension on)
        C-->>H: answer, later HIRQ.MPED
        H->>C: AD identify again
    else no answer (CD-Block ignores unknown commands)
        H->>C: 00 get status (sets CMOK again)
        Note over H: Init fails: COPRO_E_NO_SH1
    end

    Note over H,C: copro_claim(n), for every partition used
    H->>C: 44 (mode 0x80) filter n: initialise, pass every sector
    C-->>H: HIRQ.ESEL
    H->>C: 46 (flag 1) filter n true output -> partition n
    C-->>H: HIRQ.ESEL

    Note over H,C: copro_put(n, data)
    H->>C: 64 filter n, sector count
    alt free sectors
        C-->>H: HIRQ.DRDY
        H->>C: data port 0x25818000, 32-bit writes, last sector zero padded
    else buffer full
        C-->>H: HIRQ.EHST, no DRDY (COPRO_E_NO_SPACE)
    end
    H->>C: 06 end transfer
    C-->>H: HIRQ.EHST (left set); host clears DRDY

    Note over H,C: copro_module_load(module, scratch)
    H->>C: claim + delete + put package (header "DOSM", length at +8)
    H->>C: AB op 1 (load), CR2 = job id 1, CR3 high = scratch
    C-->>H: HIRQ.MPED when done
    H->>C: AC job status
    C-->>H: CR1 low 3 = done (CR4 low byte = module handle), 4 = failed
    H->>C: 51 + 62 empty the scratch partition

    Note over H,C: one job (Job::Start / Update)
    H->>C: 51 + 62 empty input and output partitions
    H->>C: put the input record (64, data, 06)
    H->>C: AB op = module handle, CR2 = 1, CR3:CR4 = in << 24 | out << 16 | extra
    Note over C: the module runs; the SH-2 keeps running the game
    loop every frame
        H->>H: read HIRQ.MPED (no command)
    end
    H->>C: AC job status
    C-->>H: done or failed, result word in CR3:CR4
    H->>C: 61 output partition, sectors
    C-->>H: HIRQ.DRDY
    H->>C: data port 32-bit reads
    H->>C: 06 end transfer
    C-->>H: HIRQ.EHST
```

Delete (62) is sent only when 51 reports sectors in the partition, because the firmware rejects
62 on an empty partition. `copro_release()` waits for a running job and then empties every
claimed partition.
