/*
 * Northern Islands (Turks): the memory controller sequencer's microcode
 * load, Linux ni.c ni_mc_load_microcode step for step (see
 * velocity9x\eg_mc_seq.h for why).
 *
 * Linux runs it once at startup, with the display still scanning out of
 * the memory being retrained, and only when the sequencer is not already
 * running: a card whose BIOS started it is left alone, as here.
 */
#include "velocity9x/eg_mc_seq.h"

/* ni.c turks_io_mc_regs: index and data pairs for MC_SEQ_IO_DEBUG, written
 * before the microcode. Copyright 2010 Advanced Micro Devices, Inc., under
 * the MIT licence ni.c carries. */
static const v9x_u32 v9x_eg_turks_io_mc_regs[V9X_EG_TURKS_IO_MC_REGS][2] = {
    { 0x00000077ul, 0xff010100ul },
    { 0x00000078ul, 0x00000000ul },
    { 0x00000079ul, 0x00001434ul },
    { 0x0000007aul, 0xcc08ec08ul },
    { 0x0000007bul, 0x00040000ul },
    { 0x0000007cul, 0x000080c0ul },
    { 0x0000007dul, 0x09000000ul },
    { 0x0000007eul, 0x00210404ul },
    { 0x00000081ul, 0x08a8e800ul },
    { 0x00000082ul, 0x00030444ul },
    { 0x00000083ul, 0x00000000ul },
    { 0x00000085ul, 0x00000001ul },
    { 0x00000086ul, 0x00000002ul },
    { 0x00000087ul, 0x48490000ul },
    { 0x00000088ul, 0x20244647ul },
    { 0x00000089ul, 0x00000005ul },
    { 0x0000008bul, 0x66030000ul },
    { 0x0000008cul, 0x00006603ul },
    { 0x0000008dul, 0x00000100ul },
    { 0x0000008ful, 0x00001c0aul },
    { 0x00000090ul, 0xff000001ul },
    { 0x00000094ul, 0x00101101ul },
    { 0x00000095ul, 0x00000ffful },
    { 0x00000096ul, 0x00116ffful },
    { 0x00000097ul, 0x60010000ul },
    { 0x00000098ul, 0x10010000ul },
    { 0x00000099ul, 0x00006000ul },
    { 0x0000009aul, 0x00001000ul },
    { 0x0000009ful, 0x00936a00ul }
};

int v9x_eg_mc_seq_needs_load(v9x_u32 misc0, v9x_u32 sup_cntl)
{
    v9x_u32 type = (misc0 >> V9X_EG_MC_SEQ_MISC0_TYPE_SHIFT) &
                   V9X_EG_MC_SEQ_MISC0_TYPE_MASK;

    return type == V9X_EG_MC_SEQ_MISC0_GDDR5 &&
           (sup_cntl & V9X_EG_MC_SEQ_RUN) == 0ul;
}

int v9x_eg_mc_seq_start(const struct v9x_atom_io *io)
{
    v9x_u32 misc0;
    v9x_u32 sup_cntl;
    v9x_u32 index;

    misc0 = io->read(io->context, V9X_EG_MC_SEQ_MISC0);
    sup_cntl = io->read(io->context, V9X_EG_MC_SEQ_SUP_CNTL);
    if (((misc0 >> V9X_EG_MC_SEQ_MISC0_TYPE_SHIFT) &
         V9X_EG_MC_SEQ_MISC0_TYPE_MASK) != V9X_EG_MC_SEQ_MISC0_GDDR5) {
        return V9X_EG_MC_SEQ_NOT_GDDR5;
    }
    if (!v9x_eg_mc_seq_needs_load(misc0, sup_cntl)) {
        return V9X_EG_MC_SEQ_ALREADY_RUNNING;
    }

    /* Reset the engine and make its program memory writable. */
    io->write(io->context, V9X_EG_MC_SEQ_SUP_CNTL, V9X_EG_MC_SEQ_CNTL_RESET);
    io->write(io->context, V9X_EG_MC_SEQ_SUP_CNTL,
              V9X_EG_MC_SEQ_CNTL_WRITABLE);

    for (index = 0ul; index < V9X_EG_TURKS_IO_MC_REGS; ++index) {
        io->write(io->context, V9X_EG_MC_SEQ_IO_DEBUG_INDEX,
                  v9x_eg_turks_io_mc_regs[index][0]);
        io->write(io->context, V9X_EG_MC_SEQ_IO_DEBUG_DATA,
                  v9x_eg_turks_io_mc_regs[index][1]);
    }
    for (index = 0ul; index < V9X_EG_TURKS_MC_UCODE_DWORDS; ++index) {
        io->write(io->context, V9X_EG_MC_SEQ_SUP_PGM,
                  v9x_eg_turks_mc_microcode[index]);
    }

    /* Back into the active state: reset, then active, then run. */
    io->write(io->context, V9X_EG_MC_SEQ_SUP_CNTL, V9X_EG_MC_SEQ_CNTL_RESET);
    io->write(io->context, V9X_EG_MC_SEQ_SUP_CNTL,
              V9X_EG_MC_SEQ_CNTL_ACTIVE);
    io->write(io->context, V9X_EG_MC_SEQ_SUP_CNTL, V9X_EG_MC_SEQ_RUN);

    /* Linux does not fail on a timeout; it is reported here so the record
     * can tell a sequencer that never trained. */
    for (index = 0ul; index < V9X_EG_MC_TRAIN_TIMEOUT_US; ++index) {
        if ((io->read(io->context, V9X_EG_MC_IO_PAD_CNTL_D0) &
             V9X_EG_MC_TRAIN_DONE) != 0ul) {
            return V9X_EG_MC_SEQ_LOADED;
        }
        io->delay_us(io->context, 1ul);
    }
    return V9X_EG_MC_SEQ_TRAIN_TIMEOUT;
}
