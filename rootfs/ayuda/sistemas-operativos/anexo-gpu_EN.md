<!-- categoria: Conoce SaguiOS/Sistemas operativos; orden: 14; titulo: Appendix, how a GPU is really programmed -->
# Appendix, how a GPU is really programmed

[Español](anexo-gpu.md) · [Português](anexo-gpu_PT.md) · [English](anexo-gpu_EN.md)

> Chapter 11 explains what a GPU does for the desktop and for games. This appendix goes one floor down: what is inside, how the driver
> talks to it (commands in a ring, fences, microcode, a page table of its own, clocks) and why, sometimes, the CPU wins. All the
> examples come from the SaguiOS code. Part of that code still lives in the work branch `v8.5.9r3-gcn3d` (D608 and D618, **experimental**,
> tested on a single real laptop): the citations to those files carry the line number of that branch.

## 1. What is inside a GPU

A GPU is not "a graphics processor": it is a board (or a piece of an APU chip) with **several engines** that work at the same time and
share the work, each with its own command queue:

- **Copy engine (DMA, the SDMA in AMD).** It moves blocks of memory, fills rectangles, writes a word. It cannot draw, but it copies at
  several GB/s without using the CPU. It is what SaguiOS's 2D uses on the Radeon GCN (`kernel/dispositivos/gcn_sdma.c:165-176`).
- **Graphics engine (GFX).** It runs triangles and shaders. In AMD it is driven by the **CP** (*command processor*), a microcontroller that
  reads packets and hands them out to the pipeline. The commands are called **PM4** packets (`kernel/inc/gcn_pm4.h:22-24`).
- **Compute engine.** AMD's MEC, for programs that draw nothing. SaguiOS does not use it: the MEC microcode (256 KB) is not loaded
  (D618).
- **Display controller (DCE in AMD).** It reads the framebuffer from memory and generates the video signal, with neither the SDMA nor the CP
  involved. A driver has to know **which** controller is showing **which** surface before writing over it:
  `gcn_sdma_crtc_mostra` compares size, format, pitch and address with what the BIOS left in place (`kernel/dispositivos/gcn_sdma.c:56-68`).

**Why the CPU does not "call functions" of the GPU.** A function call jumps to code that runs on the same processor and shares its
stack. The GPU is another processor, with another instruction set and another speed; the CPU cannot wait for it, stopped, at every operation.
The way to talk is the one from chapter 9: the CPU **writes commands in memory** and **notifies** through a register (memory-mapped I/O,
MMIO); the GPU reads them on its own (DMA) and, when it finishes, leaves a mark. It is a queue system between two processors, not a call.

**Memory.** A desktop GPU carries its own **VRAM** (video memory) and the CPU sees it only through a window of the bus (PCI BAR 0). An
APU (CPU and GPU on the same chip, like the test laptop) has no separate memory: the BIOS **steals** a piece of the RAM (512 MB in the
HP EliteBook 745 G3) and the GPU treats it as its VRAM (D608, point 6). For the GPU that memory has addresses of its own, those of the
**memory controller** (MC): they are not the CPU's physical ones. On the 745 G3 the MC's "VRAM" starts at `0xF4_0000_0000`, while the CPU
sees that same stolen memory at physical `0xA000_0000` (D618). Translating between the two worlds is part of the driver's job.

## 2. Command rings and fences

The universal method is a **ring** (circular buffer) in memory with two pointers, each with **a single writer**:

- `wptr` (write pointer): moved by the **CPU**, the producer; it writes it into a GPU register to notify.
- `rptr` (read pointer): moved by the **GPU**, the consumer, and it leaves it for the CPU in a register or, better, in memory.

```
   ring (circular, N words)
   +----+----+----+----+----+----+----+----+----+----+
   | P0 | P0 | P0 | P1 | P1 | .. | .. | .. | .. | .. |
   +----+----+----+----+----+----+----+----+----+----+
          ^                   ^
          |                   |
        rptr                wptr
       (GPU)               (CPU)

   CPU:  free = (rptr - wptr - 1) & (N - 1)
         ring[wptr] = word;  wptr = (wptr + 1) & (N - 1)
         NOP ... NOP;  barrier;  WPTR register = wptr
   GPU:  while (rptr != wptr) { run packet; rptr++ }
         FENCE packet: memory[addr] = seq
```

The CPU does four things: it looks at how much is free, it writes the packet at `ring[wptr]` and advances `wptr`, it pads with `NOP` up to
the alignment, and it puts a write barrier before writing the `WPTR` register: that is the "doorbell". The GPU reads packets while
`rptr != wptr`, runs each one and advances `rptr`. The fence is one more packet: when the engine reaches it, it writes a number in memory.

This is the producer and consumer of chapter 7 (section 1.8), but **without semaphores or locks**: with a single producer and a single
consumer, and each pointer with a single writer, there is no race condition. The CPU sees an `rptr` that may be **stale** (the GPU has
already moved on, but the CPU has not read it again), and that only makes it cautious: it believes there is less room than there is. Since the
pointer only grows, an old value is always a **lower bound** and is safe. SaguiOS takes advantage of this to avoid paying for an expensive
read on every packet (`kernel/dispositivos/acel_gcn_sdma.c:218-221`).

The real code, without comments (`kernel/dispositivos/acel_gcn_sdma.c:275-295`):

```
static uint32_t rptr_lido(void)
{
    uint32_t b = rptr_registro ? rd(SDMA_RB_RPTR) : ler_ctrl(CTRL_RPTR);
    return (b >> 2) & (RING_DW - 1);
}
static uint32_t livre(void) { return (rptr_lido() - wptr - 1) & (RING_DW - 1); }

static void emitir(uint32_t v)
{
    ring[wptr] = v;
    wptr = (wptr + 1) & (RING_DW - 1);
    if (livre_anel) livre_anel--;
}

static void submeter(void)
{
    while (wptr & (SDMA_ALINHA_DW - 1)) emitir(SDMA_NOP);
    hdp_vaciar();
    wr(SDMA_RB_WPTR, wptr << 2);
}
```

Three details that are pure operating systems:

- **The ring size is a power of 2** and the indexes are masked (`& (RING_DW - 1)`) instead of using `%`. The SDMA ring takes
  64 KB, that is 16 384 words (D608, point 4). **One word is always left free** (`- 1`) to tell "empty" from "full".
- **`hdp_vaciar()` is a barrier.** The CPU writes the ring through a write-combining path (the HDP, the GPU's "host data path"; section 4);
  if it did not flush the pending writes before touching `wptr`, the GPU could see the new pointer and read an old ring. It is the same
  memory-ordering problem as in chapter 7, between two different processors.
- **`rptr` through memory.** The engine writes its read pointer in a control page of ours (`RPTR_WRITEBACK`, D608) because reading the
  register over the bus costs a flush and an uncached read, 1 to 2 us (comment in `kernel/dispositivos/acel_gcn_sdma.c:218-220`).

### 2.1 The fence

How does the CPU know the GPU has finished? **It does not:** it puts a **fence** in the ring, a packet that, when executed, writes a
number at a memory address. When that number appears, everything before it has finished. It is a semaphore raised by the hardware
(`kernel/dispositivos/gcn_sdma.c:199-207` is the packet; the wait, `kernel/dispositivos/acel_gcn_sdma.c:334-346`):

```
static bool esperar_valla(uint32_t ms)
{
    uint32_t p[SDMA_PKT_VALLA_DW];
    seq++;
    if (!pacote(p, sdma_pkt_valla(p, mc64(mc_ctrl + CTRL_VALLA * 4), seq))) return false;
    submeter();
    acel_prazo_t pz;
    acel_prazo(&pz, ms);
    while (ler_ctrl(CTRL_VALLA) != seq)
        if (acel_prazo_esgotado(&pz)) { diagnostico("tiempo agotado esperando la valla"); return false; }
    pendente = false;
    return true;
}
```

It is a busy wait (chapter 7, 1.10) with a **deadline**: nothing the kernel waits for from a GPU can be infinite, because a hung GPU does
not notify (there are no interrupts in this driver: chapter 9, "polling"). An increasing number (`seq`) instead of a boolean avoids
confusing the fence of now with the one of before, like a timestamp.

**The graphics engine fence is subtler.** In the 3D pipeline there is half-done work in many stages and write caches. The PM4 packet
`EVENT_WRITE_EOP` with `CACHE_FLUSH_AND_INV_TS` writes the number only when everything before it **has finished and its caches have been flushed to memory**
(`kernel/dispositivos/gcn_pm4.c:116-126`): if the CPU read the image right after a fence that did not flush caches, it would see old pixels.

**The packets** are words with a header that says which command it is and how long it is. In the SDMA, the operation code is in the low
8 bits, a sub-code in the next ones and extra data in the high 16 (`SDMA_CABECA`, `kernel/inc/gcn_sdma.h:91`); a linear `COPY` takes 7
words (header, bytes, byte order, 64-bit source and 64-bit destination). In PM4 the header carries a type 3 in the top 2 bits, the operation
in bits 8 to 15 and the number of words in the next 14 (`GCN_PM4`, `kernel/inc/gcn_pm4.h:23`). Each family has its own format: that
is why there is one driver per family (chapter 11).

## 3. Microcode and firmware

The engines are not fixed circuits: the SDMA and the CP are **microcontrollers** (in AMD, "F32") that run an internal program, the
**microcode**, which interprets the packets of the ring. That program is loaded **by the driver** at boot, so that an engine bug can be
fixed or extended by shipping a new file, without changing the board. Without it, the ring stays unread: the engine "does not read the
ring" (message of the test, `kernel/dispositivos/acel_gcn_sdma.c:662-666`).

SaguiOS's direct load (D608, point 3) is: halt the engine (`HALT`), write 0 in `SDMA0_UCODE_ADDR`, dump the program word by word through
`SDMA0_UCODE_DATA`, write the version in `ADDR` and start. As at boot (chapter 2), it has to be brought from somewhere before everything is
running: it comes from the **ramdisk**, which is already in memory when the 2D starts, without waiting for the file system (D608, point 2).

**A file that a processor with access to memory is going to run is never loaded blindly.** Before touching the card, the kernel
analyses the 48-byte header (`kernel/dispositivos/gcn_sdma.c:83-115`): the stated size must be the file's size; the header version
the expected one; the hardware block (IP) must be the SDMA of that family and no other; the microcode must be whole words and lie
**inside** the file (an offset that goes out would allow reading someone else's memory). And then, size and **CRC-32** of the whole file
against a table (`kernel/dispositivos/gcn_sdma.c:134-150`): `carrizo_sdma.bin` is 10 624 bytes and its CRC-32 is `0xC438A53C`; a different
one is not loaded. The CRC-32 is zlib's, computed bit by bit (`kernel/dispositivos/gcn_sdma.c:70-78`); the `crc32` field of AMD's
header is not that one and is not used for validation.

**License.** Those `.bin` files come from *linux-firmware* and are not free software: `LICENSE.amdgpu` allows redistributing them **only in
binary form, unchanged and with the notice**, and forbids reverse engineering. That is why they live apart (`firmware/amdgpu/`), are
downloaded with a script that checks their SHA-256, do not go into the image with `SEM_FIRMWARE=1` and are recorded in `docs/terceros.md`
(D073). Without firmware, the 2D of those cards says it is missing and the CPU copies: **the system works the same, just slower**.

## 4. Memory: VRAM, stolen memory and the GART

### 4.1 Reading VRAM is very slow

The CPU sees the VRAM through a window of the bus. That memory cannot be cached like RAM (the GPU writes in it without telling the CPU), so it
is mapped **uncached** or with **write combining** (WC, `kernel/mem/wc.c:4-8`, D057):

- **Writing** with WC is fast: the CPU gathers the writes in a 64-byte buffer and sends the whole line at once.
- **Reading** has no fix: every read is a round trip over the bus, one word at a time, and the CPU waits for the answer.

The numbers measured on the 745 G3 (D618, results of 2026-12-03) say it better than any explanation: bringing a frame from the screen to
the program's RAM (the "return") took **521 us with the GPU and 141 ms with the CPU**, about 270 times more; the dump in the opposite
direction (RAM to screen, which the CPU does by writing) was **464 us with the GPU and 394 us with the CPU**, almost a tie. The asymmetry is
the whole lesson: a CPU writes to VRAM at ~5 GB/s and can hardly read it. That is why a graphics system draws in a back buffer in RAM and only
**copies** to the screen (chapter 11, section 1.8), and why reading the VRAM is left to the GPU whenever possible.

### 4.2 The GART: a page table for the GPU

For the GPU to copy **from or to the system RAM** (the back buffer, a program's frame) it has to be able to address it. But the PC's RAM is
cut into scattered 4 KB pages (chapter 6): there is no contiguous piece of several megabytes. The solution is the same as the CPU's: a **page
table**. The **GART** (*graphics address remapping table*) is the page table of the graphics engine: a window of MC addresses in which each page
is translated to any physical page of RAM.

```
  GPU address (MC)                       table (in stolen memory)               system RAM
  +-----------------------+            +-----+--------------------+
  | 0xFF_0000_0000 + i*4K |--- i ----->| PTE | phys page | V S N L E |-----> 4 KB page
  +-----------------------+            +-----+--------------------+          (anywhere)
        64 MB window                     16384 entries of 8 bytes
        (16384 pages)                    flat table, no second level

   i = (address - base) >> 12
   V valid, S system memory, N snoop, L read, E write
```

On the left, the address the GPU uses (a window of the MC); in the middle, the table, with an 8-byte entry per page; on the right, the 4 KB
page of system RAM, which can be anywhere. The index is `i = (address - base) >> 12`, and the five bits of the entry are: valid (V), system
memory (S), *snoop* (N), read (L) and write (E).

The numbers are those of the 745 G3 (D618, r3a): a 64 MB window at MC `0xFF_0000_0000` (16 384 pages), a flat 128 KB table in the stolen
memory (`PAGE_TABLE_DEPTH` 0, a single level; compare with the two x86 levels of chapter 6, which exist because the space is much
larger). An entry is the physical address plus five bits (`kernel/dispositivos/gcn_gart.c:41-45`):

```
uint64_t gcn_gart_pte(uint64_t fis, bool escrita)
{
    if (!fis || (fis & 0xFFFu) || (fis >> 40)) return 0;
    return fis | GCN_PTE_VALIDA | GCN_PTE_SISTEMA | GCN_PTE_SNOOP | GCN_PTE_LER | (escrita ? GCN_PTE_ESCREVER : 0u);
}
```

A page that is unaligned, null or above 40 bits **produces no entry** (it returns 0). The *snoop* bit makes the GPU consult the CPU cache
when it reads or writes that page: that way the CPU does not have to flush its cache before the GPU reads what it has just written (the same
coherence problem as the DMA of chapter 9). The window, the table and the entries are enabled with 14 registers in a fixed order and, when
shutting down, restored in the reverse order (`kernel/dispositivos/gcn_gart.c:104-143`).

**Before the GCN GART there was the one of the Radeon R5xx** (D387, `kernel/dispositivos/acel_radeon.c:255-290`): the same idea with a
16 MB window (4096 pages) and a 16 KB table in the VRAM. The important difference is the use: there the GPU only **reads** from RAM (the
dump of the back buffer), and only the "return" (D391) opens pages with write permission, during one command and no longer.

### 4.3 Page faults and the GPU's TLB

What happens if the GPU touches a page that is **not in the table**: on the CPU, an exception and the kernel decides (chapter 6, 1.4). A GPU
in the middle of a pipeline cannot be stopped and resumed so easily (there are thousands of threads in flight), so a simple driver avoids
the fault by construction: **all the pages the command is going to use are mapped before it is sent** and stay there until the fence
confirms it finished. SaguiOS adds a safety net: context 0 of the GPU's virtual memory enables `RANGE_PROTECTION_FAULT_ENABLE_DEFAULT` and
every unused entry points to a **read-only filler page** (section 8): a stray access reads known garbage and never writes anywhere.

**The TLB.** The GPU keeps translations in its own TLB (chapter 6, 1.3), and it **does not find out** that the kernel changed the table. After
changing entries it has to be **invalidated**: on the GCN, `VM_INVALIDATE_REQUEST` and an HDP flush (D618); on the R5xx, setting and
clearing a control bit, and Linux does it **twice** because of a hardware bug (`kernel/dispositivos/acel_radeon.c:405-414`). Besides, it must
be ensured that the table writes have already reached memory before invalidating: `gart_vaciar` re-reads the last entry to push them
(`kernel/dispositivos/acel_radeon.c:503-509`). It is the same discipline as the CPU's `invlpg`, with two processors.

## 5. Clocks and power

A modern graphics engine has a ladder of **performance states** (engine clock and voltage, SCLK in AMD): at rest it sits at the lowest to
use little power and stay cool. A **power management unit**, the **SMU** in AMD's APUs, is another microcontroller with a mailbox: the driver
sends it messages ("raise the clock floor", "enable DPM") and the SMU changes clocks and voltages, watching the temperature.

SaguiOS does it with only six messages (`GetFeatureStatus`, `GetMaxSclkLevel`, `SetSclkSoftMin`, `SetSclkSoftMax`,
`EnableAllSmuFeatures` and `DisableAllSmuFeatures`), with a deadline for each answer and one rule: **if a message gets no answer, no more
are sent** in that boot (D618, r3b). It is the driver model of chapter 9 again: talking to a device that may not answer, with a deadline
and a way back.

**Why a GPU with its clock at the minimum loses to the CPU.** The 745 G3's BIOS leaves the SCLK's DPM off and at level 0. The common 2D
measurement gave about **815 us with the GPU against about 340 us with the CPU**. Raising the SCLK from level 0 to 5 (394 us to change) the
autotest copy went from **813 to 569 us**, and the engine gained speed (fill from 8.6 to 10.5 GB/s; empty fence from 10.4 to 4.8 us). But:

- **the CPU kept winning** (342 us): the cost of each packet is not the engine clock, it is the bus's (section 6); and
- **the idle temperature rose from about 50-57 °C to 74-75 °C**, when the limit set for the CPU is 82 °C and the machine is a laptop that
  has to save battery.

So **a clock fixed at the maximum is no good**. The decision (D618) was a policy: `kconfig smu_gcn=libre` enables DPM and lets the SMU
raise the clock by itself with the load, and a high floor only while there is 3D work. It is the same problem as the CPU's in chapter 12
(section 1.13) and as scheduling in chapter 5: raise the clock when there is work and lower it when there is not. On the Radeon R5xx the
equivalent is a **governor** in `kernel/gui/gpu_energia.c:4-11` (D399): every 100 ms it goes up one state if 3D or 2D work non-stop for 300 ms,
goes down one after 2 s idle and does not change twice in less than 1 s, so that hysteresis avoids flapping between states.

## 6. When does the GPU pay off?

In 2D, often **it does not**. Every packet sent to the GPU has a fixed cost: writing it, notifying with `wptr`, the engine fetching it,
running it and writing the fence. On the 745 G3, a lone fence costs about 10.6 us and 44 rows copied through a sub-window took 65 us (D618,
starting point), even though the engine copies at ~4.5 GB/s. A modern CPU writes to VRAM through WC at ~5 GB/s **with no fixed cost**. A calculation:

```
  fixed_cost x speed = 10.6 us x 4.5 GB/s = 47.7 KB
```

It is a rough criterion: as long as the copy does not exceed about 48 KB, the fixed cost dominates the total time and the CPU, which does not
have it, usually wins (exercise 5 does the exact calculation). Desktop copies (a button, a cursor, a line of text) usually fall below that.

**The common autotest** does two things **before accepting the accelerator** (`kernel/gui/acel2d.c:1232-1242`): first, that the GPU gives
**the same pixels** as the CPU in many commands (D195; the complete one launches 160 at random); second, that it **pays off**:

```
lenta = us_gpu_boot > us_cpu_boot + us_cpu_boot / 2;
```

`comparar_velocidade` (`kernel/gui/acel2d.c:829-909`) does 8 copies with the GPU and the same ones with the CPU (writing the rectangle with the
fast copy) and compares the times. If the GPU is more than 50 % slower, the CPU stays and the reason is logged (`[ACEL2D] velocidad: ...
la GPU es mas lenta, se queda la CPU`). It is not a list of cards: it is a **measurement on the real machine**, because the same thing will
come out different on a virtual machine with KVM, on an APU and on a dedicated card. Decision D244 adds that an *unconfirmed* card passes the
complete autotest before being used. Intel Gen9 (D434, measured in D438) is another example: the 2D through the blitter works and **matches**
the CPU in the autotest, but 8 copies of 1912x44 take 4782 us against 191-208 us for the CPU, and the layer decides by itself to stay with the CPU.
And even if small copies lose, the engine can be kept only for the dump and the return, where it does win (D618).

What does pay off is what is **big and what the CPU cannot do well**: the full-screen dump, the return of the frame (section 4.1), 3D (chapter 11,
where keeping the vertices in the GPU took the "world" scene from 46 to 206 frames per second in D457) and shaders.

## 7. Shaders seen from the driver

A shader (chapter 11, 1.10) is a program that runs **on the GPU**, with its own instruction set. The driver has to **generate machine code**
for that processor, like an assembler (the x86 assembly appendix in this course), but for the GCN ISA. The encoder is
`kernel/dispositivos/gcn_isa.c:1-137`. For example, a SOPP-type instruction (control, with no data operands) is a 32-bit word: a fixed prefix
`0xBF8`, the operation in bits 16 to 22 and a 16-bit number (`kernel/dispositivos/gcn_isa.c:31-39`):

```
static bool sopp(gcn_isa_t *b, uint32_t op, uint32_t simm16)
{
    if (simm16 > 0xFFFFu) return falha(b);
    return emitir(b, 0xBF800000u | op << 16 | simm16, SEM_W1, false, 0);
}

bool gcn_s_endpgm(gcn_isa_t *b) { return sopp(b, 0x01u, 0); }
```

`s_endpgm` ("end of program") is operation 1 and gives the word `0xBF810000`: every shader ends like that (see `kernel/dispositivos/gcn_isa.c:120`).
Other formats (VOP2, VOP3, SMEM, MUBUF, MIMG) are 32 or 64 bits, plus an optional literal constant: the format dictates the length, as in the
x86 of the assembly appendix, only that here there are no prefixes to decode.

**How do we know the encoder is right with no GPU at hand?** The oracle is an existing compiler: the test
`tests/gcn3d_unidad.c:546-559` (branch r3) compares the encoder **byte by byte** with 44 cases from the assembler tests of **LLVM 17** (for
`s_endpgm`, `00 00 81 bf`, little-endian). It is a **differential test**: two independent implementations (LLVM and ours) must give the same.
The two shaders of the test triangle (a 10-word VS and a 12-word PS) end the same way. After that, SaguiGL's autotests (D490, D491, D518)
compare what the GPU draws with what the CPU draws, for the real shaders.

## 8. Security: a GPU is a DMA device

A GPU with access to memory is a **DMA device** (chapter 9, 1.3) that **does not obey the CPU's permissions**: it reads and writes through
physical addresses, without going through user mode or the processes' MMU. If a program manages to make a command say "copy here",
and "here" is the kernel, the GPU writes where the CPU would not let it (chapter 12, secure design principles). On a modern PC an **IOMMU**
prevents it (Intel's VT-d, AMD-Vi), which translates and filters each device's addresses. **SaguiOS does not use an IOMMU**: protection is
the driver's, and it rests on these rules, which can be read in the code:

- **Nothing before checking.** Before writing a register, D608 (point 8) checks the exact model, the microcode, the BARs, that the MMIO
  answers, which controller shows the screen and that virtual memory is off. Every wait has a deadline.
- **Everything inside the VRAM, checked.** In the 2D through the SDMA, all addresses are checked to lie inside the MC's "VRAM" and below
  4 GB (D608, points 6 and 7): a badly computed address cannot go out to the system RAM. On dedicated cards PCI *bus mastering* is
  switched off while the SDMA is ours.
- **The planned GART.** `gcn_gart_planejar` rejects any plan where the GART falls inside the VRAM, the table is not inside the aligned VRAM,
  or the fault page is not valid (`kernel/dispositivos/gcn_gart.c:47-71`).
- **The whole table, from the start, to a read-only filler page** (D618), which is also the fault page. A stray access reads known garbage and
  **writes nowhere**; only the program pages that have just been checked are opened, **with write permission only in the return region**
  and only while the command lasts (afterwards they go back to the filler).
- **Test before granting write.** Before pointing anything with write permission, the SDMA copies 64 bytes of the filler page through the
  GART to the control page; if they are not the expected ones, the GART is released and everything continues on the CPU (D618).
- **A limitation that is acknowledged.** The R5xx GART **does not look** at the read and write bits of the entries (Linux does not
  enable the check either): a "read-only" entry is still writable by the engine. What is not used is left pointing to the filler page,
  and the 2D engine only reads from the window (`kernel/dispositivos/acel_radeon.c:499-502`). It is an example of why "the hardware says it
  protects" is not enough.
- **No way back, no touching.** A hung CP cannot be recovered without a block reset (`GRBM_SOFT_RESET`) that the driver **never uses**:
  if something goes wrong, the CP is stopped, 3D is switched off and everything continues on the CPU. Before changing clocks, the driver reads
  the BIOS ones: without them there is no way back and nothing is changed (D399).

## 9. Experiments in SaguiOS

Almost everything in this appendix can be looked at without a Radeon, through the kernel log:

1. **`acel2d`** (no arguments): which accelerator is used and why, or why the CPU is used. **`acel2d probar --detalle`** (as
   administrator) repeats the complete autotest and dumps single copies of several sizes with the time of each one on the GPU and on the
   CPU: it is the curve of section 6. Afterwards, **`dmesg | grep ACEL2D`** shows the lines `velocidad: ... GPU ... us, CPU ... us` and
   `autoprueba ...`.
2. **`kconfig`** (no arguments) lists the kernel options that are saved and take effect on reboot, among them `gpu_energia` (`bios`,
   `bajo`, `alto`, `auto`, `dinamico`), which sets the policy of section 5.
3. **In QEMU**, with the same image: `./run_in_qemu.sh --gpu std`, `--gpu virtio` and `--gpu vmware` (the option is in `run_in_qemu.sh`).
   Each one is a different virtual GPU: `vmware` has a 2D accelerator (`kernel/dispositivos/acel_vmware.c`) and `virtio` a virtio-gpu display driver,
   with 3D through VirGL if the machine negotiates it (chapter 11, D472 and D473). Compare what `acel2d` says (and which `[ACEL2D]` lines
   appear in `dmesg`) with `std`, with `vmware` and with `virtio`.
4. A virtual GPU **does not have the problems of this appendix** (no slow VRAM, no SMU, no microcode), and that is the lesson: what really
   has to be programmed on a Radeon, QEMU does not emulate.

## 10. Exercises

1. (Ring) A ring of 16 384 words has `wptr = 100` and `rptr = 95`. How many free words does `livre()` compute? Repeat it with
   `wptr = 5` and `rptr = 10`.
2. (Fence) The driver sends three copies and a fence with `seq = 7`. A read of the control page returns 6. What is known about each
   copy? And if it returned 7?
3. (Memory order) What fails if `submeter()` did not call `hdp_vaciar()` before writing `wptr`?
4. (Paging) A 64 MB GART with 4 KB pages: how many entries? With 8 bytes per entry, how much does the table take? Compare it with the
   32-bit x86 page table for 4 GB (chapter 6, 1.8).
5. (Break-even point) A copy on the GPU has a fixed cost of 10 us and then copies at 8 GB/s; the CPU copies at 5 GB/s with no fixed cost. From
   what size does the GPU win? (Hint: equalize the times; 1 GB/s is 1000 bytes per us.) And if the GPU copied at 4 GB/s?
6. (Reading the VRAM) Suppose the return moves a frame of 1024 x 768 x 4 bytes (chapter 11, 1.6). With the 521 us of the GPU and the 141
   ms of the CPU from section 4.1, what average speed comes out in each case? What does that say about reading a screen pixel by pixel from the CPU?
7. (Power, in SaguiOS) Look at `acel2d energia` (clocks, temperature or "sin sensor") and `kconfig`. Explain in your own words why a GPU
   clock fixed at the maximum is not a good default policy, and which two quantities have to be balanced.

## 11. Solutions

1. `livre()` is `(rptr - wptr - 1) & 16383`. With `wptr = 100` and `rptr = 95`: `(95 - 100 - 1) & 16383` = `-6 & 16383` = **16 378** free
   (almost all: the ring is almost empty, the GPU is only 5 words behind the CPU). With `wptr = 5` and `rptr = 10`:
   `(10 - 5 - 1) & 16383` = **4** free: the CPU has almost gone all the way round and the GPU has not yet read what comes next.
2. With 6: fence 7 **has not been executed yet**, and since the commands of a ring run in order, the three copies **may be half done
   or not started**: which ones is not known; one has to wait. With 7: **all three finished** (and everything before them).
3. The CPU writes the ring through a write-combining window: some words may still be in the combining buffer when the `wptr` register
   has already reached the GPU. The GPU then reads ring positions with **old** data (garbage or old packets) and
   runs commands nobody wrote. The barrier orders things: first the packets, then the notice.
4. 64 MB / 4 KB = **16 384 entries**; at 8 bytes, **128 KB**. The 32-bit x86 table for 4 GB: 2^20 entries of 4 bytes = **4 MB** per
   process (chapter 6, 1.8). The GART is 32 times smaller: it covers only a 64 MB window and there is **one** for the whole engine.
5. With T in bytes, the GPU takes `10 + T/8000` us and the CPU `T/5000` us. Equalizing: `T (1/5000 - 1/8000) = 10`, that is `T x 3/40000 = 10`
   and `T` = **133 333 bytes** (about 130 KB): above that, the GPU wins. If the GPU copied at 4 GB/s (slower than the CPU), the parenthesis
   `1/5000 - 1/4000` comes out negative and **there is no solution**: the GPU would never win. The fixed cost decides the minimum size, but it is the
   **steady-state speed** that decides whether the GPU will ever win.
6. Frame: 1024 x 768 x 4 = **3 145 728 bytes** (3 MB). GPU: 3 MB / 521 us = about **6 GB/s**. CPU: 3 MB / 141 ms = about **22 MB/s**. Reading
   a screen from the VRAM with the CPU is about 270 times slower than with the GPU, and 22 MB/s is a read of **one word at a time** with
   a trip over the bus each time. Moral: the CPU **writes** to VRAM and the **GPU** reads it.
7. The policy depends on two quantities: **performance** (high clock, less time per command) and **temperature and battery** (high clock,
   more heat and idle consumption). SaguiOS measured 50-57 °C rising to 74-75 °C at idle with the SCLK at the maximum and, because of that,
   leaves the clock to the SMU (dynamic policy) and only asks for a high floor while there is 3D.
