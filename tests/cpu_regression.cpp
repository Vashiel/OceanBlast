// ROM-free instruction-level regressions using only the public CPU/bus API.
#include "cpu/arm920t.h"
#include "core/input_script.h"
#include <iostream>
#include <sstream>
#include <type_traits>
using namespace oceanblast;
static int failures = 0;
static void check(const char* name, bool ok) {
    std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
    failures += !ok;
}
static void thumb(Bus& b, ARM920T& c, u16 instruction) {
    b.write32(0, 0xe12fff13); // BX r3
    b.write16(0x100, instruction);
    c.setReg(3, 0x101);
    c.step();
    c.step();
}
int main() {
    static_assert(std::is_trivially_copyable<ARM920TState>::value,
                  "CPU state must remain independent of host resources");
    { Bus b; ARM920T c(b);
      c.setReg(13,0x1110); c.setReg(14,0x2220);
      b.write32(0x100,0xe121f000); // MSR CPSR_c, r0
      c.setReg(0,0x12); c.setReg(15,0x100); c.step(0);
      const ARM920TState saved=c.getState();
      c.setReg(13,0x3330); c.setReg(14,0x4440);
      c.setReg(0,0x13); c.setReg(15,0x100); c.step(0);
      const auto& state=c.getState();
      check("CPU state exposes active and banked registers across mode changes",
        state.r[13]==0x1110 && state.r[14]==0x2220 && state.r13_irq==0x3330 &&
        state.r14_irq==0x4440 && state.cpsr==c.getCPSR());
      check("Copied CPU state is independent of later interpreter execution",
        saved.r[13]==0 && saved.r13_svc==0x1110 && saved.r14_svc==0x2220 &&
        (saved.cpsr&0x1f)==0x12 && (state.cpsr&0x1f)==0x13);
    }
    { Bus b; Bus::MmuFault fault=Bus::MmuFault::NONE;
      b.write32(0x30000000,0x12345678);
      bool correct=b.readInstruction(0x30000000,false,fault)==0x12345678&&fault==Bus::MmuFault::NONE;
      b.write32(0x30000000,0xaabbccdd);
      correct=correct&&b.readInstruction(0x30000000,false,fault)==0xaabbccdd;
      correct=correct&&b.readInstruction(0x30000002,true,fault)==0xaabb;
      b.write32(0x300003fc,0x11223344);b.write32(0x30000400,0x55667788);
      correct=correct&&b.readInstruction(0x300003fc,false,fault)==0x11223344&&
              b.readInstruction(0x30000400,false,fault)==0x55667788;
      check("RAM instruction fetch observes modified code ARM Thumb and subregion boundaries",correct);
    }
    { Bus b; Bus::MmuFault fault=Bus::MmuFault::NONE;
      b.write32(0x30000000,0x11111111);b.write32(0x30200000,0x22222222);
      b.write32(0x30101000,0x30000c02);b.setTtb(0x30100000);b.setMmuEnabled(true);
      bool correct=b.readInstruction(0x40000000,false,fault)==0x11111111;
      b.write32PhysSlow(0x30101000,0x30200c02);b.flushTlb();
      correct=correct&&b.readInstruction(0x40000000,false,fault)==0x22222222;
      b.write32PhysSlow(0x30105000,0x30000c02);b.setTtb(0x30104000);
      correct=correct&&b.readInstruction(0x40000000,false,fault)==0x11111111;
      b.write32PhysSlow(0x30104c00,0x30200c02);
      correct=correct&&b.readInstruction(0x30000000,false,fault)==0x22222222;
      b.setMmuEnabled(false);
      correct=correct&&b.readInstruction(0x30000000,false,fault)==0x11111111;
      check("RAM instruction fetch invalidates on TTB MMU and guest TLB changes",correct);
      b.setMmuEnabled(true);b.write32PhysSlow(0x30105000,0x30000402);b.flushTlb();
      correct=b.readInstruction(0x40000000,false,fault)==0x11111111&&fault==Bus::MmuFault::NONE;
      b.setUserMode(true);b.readInstruction(0x40000000,false,fault);
      check("RAM instruction fetch rechecks permissions on entry to user mode",correct&&fault!=Bus::MmuFault::NONE);
    }
    { Bus b; Bus::MmuFault fault=Bus::MmuFault::NONE;
      b.write32(0,0xe3a00001);b.write32(0x30000000,0x12345678);
      b.readInstruction(0x30000000,false,fault);
      bool correct=b.readInstruction(0,false,fault)==0xe3a00001;
      correct=correct&&b.readInstruction(0x30000001,false,fault)==b.read32Phys(0x30000001);
      const u32 ramEnd = ADDR_SDRAM_BASE + ADDR_SDRAM_SIZE - 4;
      b.write32(ramEnd,0xaabbccdd);
      correct=correct&&b.readInstruction(ramEnd,false,fault)==0xaabbccdd&&
              b.readInstruction(ramEnd+2,true,fault)==0xaabb;
      b.reset();
      correct=correct&&b.readInstruction(0x30000000,false,fault)==0;
      check("Instruction fetch preserves SRAM unaligned RAM end and reset behavior",correct);
    }
    { Bus fastBus,referenceBus; ARM920T fast(fastBus),reference(referenceBus);
      reference.setSimpleAluExecution(false); bool equivalent=true;
      const u32 edges[]={0,1,0x7fffffff,0x80000000,0xffffffff};
      for (u32 flags=0;flags<16;++flags) for (u32 opcode:{0u,1u,2u,3u,4u,12u,13u,14u,15u})
        for (u32 rotation=0;rotation<16;++rotation) for (u32 immediate:{0u,1u,255u}) for (u32 left:edges) {
          const u32 instruction=0xe2000000|(opcode<<21)|(1u<<16)|(rotation<<8)|immediate;
          for (Bus* bus:{&fastBus,&referenceBus}) {
            bus->write32(0x30000000,0xe128f004); bus->write32(0x30000004,instruction);
          }
          for (ARM920T* cpu:{&fast,&reference}) {
            cpu->setReg(0,0x12345678); cpu->setReg(1,left); cpu->setReg(4,flags<<28);
            cpu->setReg(15,0x30000000); cpu->step(); cpu->step();
          }
          for (int reg=0;reg<16;++reg) equivalent=equivalent&&fast.getReg(reg)==reference.getReg(reg);
          equivalent=equivalent&&fast.getCPSR()==reference.getCPSR()&&fast.getLastCycles()==reference.getLastCycles();
        }
      check("Immediate ALU path preserves rotations edge arithmetic flags and cycle counts",equivalent);
    }
    { Bus fastBus,referenceBus; ARM920T fast(fastBus),reference(referenceBus);
      reference.setSimpleAluExecution(false); bool equivalent=true;
      const u32 edges[]={0,1,0x7fffffff,0x80000000,0xffffffff};
      for (unsigned nzcv=0;nzcv<16;++nzcv) for (u32 opcode:{0u,1u,2u,3u,4u,8u,9u,10u,11u,12u,13u,14u,15u})
        for (u32 left:edges) for (u32 right:edges) for (bool immediate:{false,true}) {
          // Logical rotated immediates replace C; unshifted registers preserve
          // it. Arithmetic operations derive C/V from the arithmetic result.
          const u32 operand=immediate ? 0x480u : 2u;
          const u32 instruction=0xe0100000|(u32(immediate)<<25)|(opcode<<21)|(1u<<16)|operand;
          for (Bus* b:{&fastBus,&referenceBus}) {
            b->write32(0x30000000,0xe128f004); b->write32(0x30000004,instruction);
          }
          for (ARM920T* c:{&fast,&reference}) {
            c->setReg(0,0x12345678);c->setReg(1,left);c->setReg(2,right);c->setReg(4,nzcv<<28);
            c->setReg(15,0x30000000);c->step();c->step();
          }
          for (int reg=0;reg<16;++reg) equivalent=equivalent&&fast.getReg(reg)==reference.getReg(reg);
          equivalent=equivalent&&fast.getCPSR()==reference.getCPSR()&&fast.getLastCycles()==reference.getLastCycles();
        }
      check("Flag-setting ALU path preserves carry overflow test destinations and cycle counts",equivalent);
    }
    { Bus fastBus,referenceBus; ARM920T fast(fastBus),reference(referenceBus);
      reference.setSimpleAluExecution(false);
      uint32_t random = 0x9182acdf;
      auto next = [&]() { random ^= random << 13; random ^= random >> 17; random ^= random << 5; return random; };
      bool equivalent = true;
      for(unsigned trial=0;trial<8192;++trial) {
          const uint32_t opcode=next()&15,rd=next()&15,rn=next()&15,rm=next()&15;
          const bool immediate=next()&1,flags=next()&1;
          const uint32_t operand=immediate ? next()&4095 : rm|(next()&0xfe0);
          const uint32_t word=0xe0000000|(uint32_t(immediate)<<25)|(opcode<<21)|(uint32_t(flags)<<20)|(rn<<16)|(rd<<12)|operand;
          for(int reg=0;reg<15;++reg){const uint32_t value=next();fast.setReg(reg,value);reference.setReg(reg,value);}
          for(Bus* b:{&fastBus,&referenceBus})b->write32(0x30000000,word);
          fast.setReg(15,0x30000000);reference.setReg(15,0x30000000);fast.step();reference.step();
          for(int reg=0;reg<16;++reg)equivalent=equivalent&&fast.getReg(reg)==reference.getReg(reg);
          equivalent=equivalent&&fast.getCPSR()==reference.getCPSR()&&fast.getLastCycles()==reference.getLastCycles();
      }
      check("Simple ALU path preserves reference registers flags cycles and PC operands",equivalent);
    }
    { Bus fastBus,referenceBus; ARM920T fast(fastBus),reference(referenceBus);
      reference.setSimpleAluExecution(false); bool equivalent=true;
      const u32 edges[]={0,1,0x7fffffff,0x80000000,0xffffffff};
      for (unsigned nzcv=0;nzcv<16;++nzcv) for (u32 opcode:{0u,1u,2u,3u,4u,12u,13u,14u,15u}) for (unsigned type=0;type<4;++type)
        for (unsigned amount=0;amount<32;++amount) for (u32 value:edges)
          for (bool pcSource:{false,true}) for (bool flags:{false,true}) {
            const u32 instruction=0xe0010000|(opcode<<21)|(u32(flags)<<20)|(amount<<7)|(type<<5)|(pcSource?15u:2u);
            for (Bus* b:{&fastBus,&referenceBus}) {
              b->write32(0x30000000,0xe128f004);b->write32(0x30000004,instruction);
            }
            for (ARM920T* c:{&fast,&reference}) {
              c->setReg(1,0x01010101);c->setReg(2,value);c->setReg(4,nzcv<<28);
              c->setReg(15,0x30000000);c->step();c->step();
            }
            for (int reg=0;reg<16;++reg) equivalent=equivalent&&fast.getReg(reg)==reference.getReg(reg);
            equivalent=equivalent&&fast.getCPSR()==reference.getCPSR()&&fast.getLastCycles()==reference.getLastCycles();
          }
      check("Constant ALU shifts preserve all amounts carry flags PC operands and RRX",equivalent);
    }
    { Bus fastBus,referenceBus; ARM920T fast(fastBus),reference(referenceBus);
      reference.setSimpleAluExecution(false);bool equivalent=true;
      for(unsigned flags=0;flags<16;++flags)for(unsigned condition=0;condition<16;++condition){
          for(Bus* b:{&fastBus,&referenceBus}){b->write32(0x30000000,0xe128f004);b->write32(0x30000004,(condition<<28)|0x02810003);}
          for(ARM920T* c:{&fast,&reference}){c->setReg(15,0x30000000);c->setReg(4,flags<<28);c->setReg(0,2);c->setReg(1,7);c->step();c->step();}
          equivalent=equivalent&&fast.getReg(0)==reference.getReg(0)&&fast.getCPSR()==reference.getCPSR()&&fast.getLastCycles()==reference.getLastCycles();
      }
      check("Simple ALU path reevaluates every condition against current NZCV flags",equivalent);
    }

    { Bus b; ARM920T c(b); b.write32(0,0xe2933001); b.write32(4,0xe7910062);
      c.setReg(3,0xffffffff); c.setReg(1,0xb0000000); c.setReg(2,0); b.write32(0x30000000,0x12345678); c.step(); c.step();
      check("ARM memory RRX offset uses CPSR carry",c.getReg(0)==0x12345678); }
    for (u32 offset=1; offset<=3; ++offset) {
        Bus b; ARM920T c(b); b.write32(0,0xe5910000); c.setReg(1,0x30000100+offset);
        b.write32(0x30000100,0x12345678); b.write32(0x30000104,0xaabbccdd); c.step();
        const u32 expected = (0x12345678u >> (offset*8)) | (0x12345678u << (32-offset*8));
        check("ARM unaligned LDR rotates an aligned word",c.getReg(0)==expected);
    }
    { Bus b; ARM920T c(b); b.write32(0,0xe5810000); c.setReg(1,0x30000101); c.setReg(0,0x12345678);
      b.write32(0x30000104,0xaabbccdd); c.step();
      check("ARM unaligned STR aligns without corrupting next word",b.read32(0x30000100)==0x12345678 && b.read32(0x30000104)==0xaabbccdd); }
    { Bus b; ARM920T c(b); c.setReg(1,0x30000100); c.setReg(2,1); b.write32(0x30000100,0x12345678);
      thumb(b,c,0x5888); check("Thumb unaligned LDR rotates an aligned word",c.getReg(0)==0x78123456); }
    { std::vector<InputEvent> events; std::string error;
      std::istringstream valid("# step mask\n0 0\n100 0x100 # Start\n200 0\n");
      check("Input replay parses timed presses and release",readInputScript(valid,events,error) && events.size()==3 && events[1].step==100 && events[1].mask==0x100 && events[2].mask==0);
      std::istringstream unordered("100 1\n50 0\n");
      check("Input replay rejects unordered events",!readInputScript(unordered,events,error) && events.empty());
      std::istringstream media("0 7c00\n1 0\n");
      check("Input replay accepts third action and media transport/seek bits",readInputScript(media,events,error) && events[0].mask==0x7c00);
      std::istringstream invalid("0 8000\n");
      check("Input replay rejects unsupported button bits",!readInputScript(invalid,events,error)); }
    { Bus b; ARM920T c(b); b.write32(0,0xe11000a1); c.setReg(0,1); c.setReg(1,3); c.step();
      check("ARM TST receives carry from shifted operand",(c.getCPSR()&FLAG_C) && !(c.getCPSR()&FLAG_Z) && c.getReg(0)==1); }
    { Bus b; ARM920T c(b); b.write32(0,0xe13000a1); c.setReg(0,1); c.setReg(1,3); c.step();
      check("ARM TEQ receives carry and zero without register write",(c.getCPSR()&FLAG_C) && (c.getCPSR()&FLAG_Z) && c.getReg(0)==1); }
    for (u16 op = 0; op < 8; ++op) {
        Bus b; ARM920T c(b);
        c.setReg(0, 0x1234abcd); c.setReg(1, 0x30000100); c.setReg(2, 4);
        b.write32(0x30000104, 0x89abcdef);
        thumb(b,c,static_cast<u16>(0x5000 | (op << 9) | (2 << 6) | (1 << 3)));
        const char* names[] = {"Thumb STR register", "Thumb STRH register", "Thumb STRB register", "Thumb LDSB register",
                               "Thumb LDR register", "Thumb LDRH register", "Thumb LDRB register", "Thumb LDSH register"};
        const u32 expected[] = {0x1234abcd,0x89ababcd,0x89abcdcd,0xffffffef,0x89abcdef,0xcdef,0xef,0xffffcdef};
        check(names[op], (op < 3 ? b.read32(0x30000104) : c.getReg(0)) == expected[op]);
    }
    { Bus b; ARM920T c(b); c.setReg(13,0x30000200); c.setReg(0,0x11223344); c.setReg(14,0x12345678);
      thumb(b,c,0xb501); // PUSH {r0,lr}
      check("Thumb PUSH stores low register and LR",c.getSP()==0x300001f8 && b.read32(c.getSP())==0x11223344 && b.read32(c.getSP()+4)==0x12345678); }
    { Bus b; ARM920T c(b); c.setReg(13,0x30000200); b.write32(0x30000200,0x11223344); b.write32(0x30000204,0x201);
      thumb(b,c,0xbd01); // POP {r0,pc}
      check("Thumb POP restores registers and branches",c.getReg(0)==0x11223344 && c.getSP()==0x30000208 && c.getPC()==0x200 && c.isThumb()); }
    { Bus b;
      b.write32(0x4b000080,0x30010000); b.write32(0x4b000088,0x55000010);
      b.write32(0x4b00008c,1); b.write32(0x4b000090,16|(1u<<20)|(1u<<22)); b.write32(0x4b0000a0,2);
      check("DMA current source starts at configured buffer",b.read32(0x4b000098)==0x30010000);
      b.write32(0x4b000080,0x30020000); b.tick((uint64_t(32)*20000000/22050/4)/2);
      check("DMA pointer advances through latched source",b.read32(0x4b000098)==0x30010010 && b.read32(0x4b000094)==8);
      check("DMA fixed IIS destination does not advance",b.read32(0x4b00009c)==0x55000010);
      b.tick(100000);
      check("DMA completion exposes end pointer",b.read32(0x4b000098)==0x30010020 && b.read32(0x4b000094)==0); }
    { Bus b;
      b.write32(0x4b000080,0x30010000); b.write32(0x4b000090,16); b.write32(0x4b0000a0,2);
      b.write32(0x4b000080,0x30020000); b.write32(0x4b000090,32);
      check("DMA current count is independent of queued count",b.read32(0x4b000094)==16);
      b.tick(150000);
      check("DMA autoreload latches queued buffer before IRQ",b.read32(0x4b000094)==32 && (b.getMmio(0x4a000000)&(1u<<19)));
      b.write32(0x4b000090,32|(1u<<22)); b.tick(150000);
      check("DMA NORELOAD stops after current buffer",b.read32(0x4b000094)==0 && !(b.read32(0x4b0000a0)&2)); }
    { Bus b; ARM920T c(b); b.write32(0,0xe1b00021); c.setReg(1,0x80000000); c.step();
      check("ARM immediate LSR zero encoding means 32",c.getReg(0)==0 && (c.getCPSR()&FLAG_C)); }
    { Bus b; ARM920T c(b); b.write32(0,0xe1b00041); c.setReg(1,0x80000000); c.step();
      check("ARM immediate ASR zero encoding means 32",c.getReg(0)==0xffffffff && (c.getCPSR()&FLAG_C)); }
    { Bus b; ARM920T c(b); b.write32(0,0xe1b00061); c.setReg(1,3); c.step();
      check("ARM RRX uses old carry and bit zero",c.getReg(0)==1 && (c.getCPSR()&FLAG_C)); }
    { Bus b; ARM920T c(b); b.write32(0,0xe0a00081); c.setReg(0,10); c.setReg(1,0x80000000); c.step();
      check("ARM ADC uses CPSR carry rather than shifter carry",c.getReg(0)==10); }
    { Bus b; ARM920T c(b); b.write32(0,0xe1b00271); c.setReg(1,0x80000000); c.setReg(2,32); c.step();
      check("ARM register ROR 32 updates carry from bit31",c.getReg(0)==0x80000000 && (c.getCPSR()&FLAG_C)); }
    { Bus b; ARM920T c(b); b.write32(0,0xe2900001); c.setReg(0,0xffffffff); c.step();
      check("ARM ADDS overflow-to-zero carries",c.getReg(0)==0 && (c.getCPSR()&FLAG_C) && (c.getCPSR()&FLAG_Z)); }
    { Bus b; ARM920T c(b); c.setReg(0,0xffffffff); c.setReg(1,1); thumb(b,c,0x1840); // ADDS r0,r0,r1
      check("Thumb aliased ADDS uses original operands for carry",c.getReg(0)==0 && (c.getCPSR()&FLAG_C)); }
    { Bus b; ARM920T c(b); c.setReg(0,0x80000000); thumb(b,c,0x0040); // LSLS r0,r0,#1
      check("Thumb LSLS updates carry",c.getReg(0)==0 && (c.getCPSR()&FLAG_C)); }
    { Bus b; ARM920T c(b); c.setReg(0,0x200); thumb(b,c,0x4700); // BX r0
      check("Thumb BX returns to ARM",c.getPC()==0x200 && !c.isThumb()); }
    { Bus b; ARM920T c(b); c.setReg(0,0x30000000); b.write32(0x30000000,0x12345678); thumb(b,c,0x6801); // LDR r1,[r0]
      check("Thumb LDR word executes",c.getReg(1)==0x12345678); }
    { Bus b; ARM920T c(b); thumb(b,c,0xdf00); // SWI 0
      check("Thumb SWI enters supervisor vector with Thumb return address",c.getPC()==8 && c.getLR()==0x102 && !c.isThumb()); }
    { Bus b; ARM920T c(b); b.write32(0,0xe121f001); c.setReg(1,0x10); c.step(); // MSR CPSR_c,r1
      b.write32(4,0xe121f001); c.setReg(1,0x13); c.step();
      check("User MSR cannot switch to privileged SVC mode",(c.getCPSR()&31)==0x10); }
    { Bus b; ARM920T c(b);
      for(u32 address=0;address<6000;address+=4)b.write32(address,0xe1a00000);
      b.write32(0x4b000080,0x30010000);b.write32(0x4b000090,16|(1u<<20)|(1u<<22));b.write32(0x4b0000a0,2);
      for(unsigned i=0;i<1000;++i)c.step(0);
      check("Diagnostic CPU steps execute without advancing DMA time",c.getPC()==4000 && b.read32(0x4b000094)==16);
      for(unsigned i=0;i<500;++i)c.step();
      check("Default CPU steps still advance the peripheral clock",c.getPC()==6000 && b.read32(0x4b000094)==15);
    }
    for (unsigned ratio : {1u,2u,4u}) {
      Bus b;ARM920T c(b);c.setReg(15,0x30000000);
      b.write32(0x4c000004,0x52011);b.write32(0x4c000014,3);
      for(u32 i=0;i<8000*ratio;++i)b.write32(0x30000000+i*4,0xe1a00000);
      size_t samples=0;b.setAudioCallback([&](const int16_t*,size_t count){samples+=count;});
      b.write32(0x4b000080,0x30010000);b.write32(0x4b000088,0x55000010);
      b.write32(0x4b000090,16|(1u<<20)|(1u<<22));b.write32(0x4b0000a0,2);
      b.write32(0x5100003c,30000);b.write32(0x51000008,(1u<<20)|(1u<<21));
      for(unsigned step=0;step<8000*ratio;++step)c.step(step%ratio==0?1:0);
      check("CPU ratio preserves DMA completion and timer elapsed time",samples==16 && b.read32(0x4b000094)==0 && b.read32(0x51000040)==21000 && c.getPC()==0x30000000+8000*ratio*4);
    }
    { Bus b;ARM920T c(b);b.write32(0,0xe121f000);c.setReg(0,0x13);c.step();
      b.write32(0x4c000004,0x52011);b.write32(0x4c000014,3);
      b.write32(0x5100003c,1000);b.write32(0x51000008,(1u<<20)|(1u<<21));
      b.write32(0x4a000008,~1u);b.setButtonMask(1u<<4);c.step(10);
      check("IRQ entry advances the caller's peripheral budget",c.getPC()==0x18 && b.read32(0x51000040)==989);
    }
    { Bus b; ARM920T c(b);
      b.write32(0,0xe891000c);   // LDMIA r1,{r2,r3}
      b.write32(4,0xe8840003);   // STMIA r4,{r0,r1}
      b.write32(0x30000100,0x11111111); b.write32(0x30000104,0x22222222);
      c.setReg(1,0x30000102); c.setReg(4,0x30000201); c.setReg(0,0xaaaaaaaa); c.step();
      c.setReg(0,0xaaaaaaaa); c.step();
      check("LDM/STM ignore address bits [1:0] without alignment checking",
            c.getReg(2)==0x11111111 && c.getReg(3)==0x22222222 &&
            b.read32Phys(0x30000200)==0xaaaaaaaa && b.read32Phys(0x30000204)==0x30000102);
    }
    { Bus b; ARM920T c(b);
      b.write32(0,0xee100f30);   // MRC p15,0,r0,c0,c0,1 (cache type)
      b.write32(4,0xee101f10);   // MRC p15,0,r1,c0,c0,0 (main ID)
      c.step(); c.step();
      check("CP15 c0 opcode_2 1 returns the ARM920T cache type",c.getReg(0)==0x0d172172 && c.getReg(1)==0x41009200);
    }
    { Bus b; ARM920T c(b);
      b.write32(0,0xe121f000);   // MSR CPSR_c, r0 (enter user mode)
      b.write32(4,0xee070f3e);   // MCR p15,0,r0,c7,c14,1
      c.setReg(0,0x10); c.step(); c.step();
      check("User-mode CP15 access takes the Undefined Instruction trap",
            c.getPC()==4 && (c.getCPSR()&0x1f)==0x1b && c.getReg(14)==8);
    }
    // Supervisor LDRT/STRT use user permissions; a manager domain skips them.
    for (const u32 dacr : {0x5u, 0xdu}) {
        Bus b; ARM920T c(b);
        b.write32(0,0xe4a01004);       // STRT r1,[r0],#4
        b.write32(4,0xe4b32000);       // LDRT r2,[r3],#0
        b.write32(8,0xe5801000);       // STR  r1,[r0] (ordinary supervisor store)
        b.write32(0x30000000,0x11111111); b.write32(0x30200000,0x22222222);
        b.write32(0x30100000,0x00000c02);  // VA 0: domain 0, AP=3
        b.write32(0x30101000,0x30000822);  // VA 0x40000000: domain 1, AP=2 (user read-only)
        b.write32(0x30101004,0x30200422);  // VA 0x40100000: domain 1, AP=1 (privileged only)
        b.setTtb(0x30100000); b.setDacr(dacr); b.setMmuEnabled(true);
        const bool manager=dacr==0xdu;
        c.setReg(0,0x40000000); c.setReg(1,0xcafef00d); c.setReg(3,0x40100000); c.step();
        const bool storeOk=manager
            ? c.getPC()==4 && c.getReg(0)==0x40000004 && b.read32Phys(0x30000000)==0xcafef00d
            : c.getPC()==0x10 && c.getState().cp15_fsr==0x1d && c.getReg(0)==0x40000000 && b.read32Phys(0x30000000)==0x11111111;
        check(manager?"Manager-domain STRT bypasses the user-page write protection"
                     :"Client-domain STRT to a user read-only page takes a data abort with its domain",storeOk);
        c.setReg(15,4); c.setReg(2,0); c.step();
        const bool loadOk=manager ? c.getPC()==8 && c.getReg(2)==0x22222222
                                  : c.getPC()==0x10 && c.getState().cp15_fsr==0x1d && c.getReg(2)==0;
        check(manager?"Manager-domain LDRT reads a privileged-only page"
                     :"Client-domain LDRT from a privileged-only page takes a data abort",loadOk);
        c.setReg(15,8); c.setReg(0,0x40000000); c.step();
        check("Ordinary supervisor STR keeps privileged write access",c.getPC()==12 && b.read32Phys(0x30000000)==0xcafef00d);
    }
    std::cout << failures << " failure(s)\n";
    return failures ? 1 : 0;
}
