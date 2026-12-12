
import pefile, capstone
pe = pefile.PE(r"C:\Program Files\Common Files\VST3\SC Equalizer.vst3\Contents\x86_64-win\SC Equalizer.vst3", fast_load=True)
rva = 0x2839b0
data = pe.get_data(rva - 96, 160)
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for ins in md.disasm(data, rva - 96):
    mark = "  <<< FAULT" if ins.address == rva else ""
    print(f"0x{ins.address:x}: {ins.mnemonic} {ins.op_str}{mark}")
