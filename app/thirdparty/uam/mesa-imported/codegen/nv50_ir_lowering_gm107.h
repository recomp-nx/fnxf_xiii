#include "codegen/nv50_ir_lowering_nvc0.h"

namespace nv50_ir {

class GM107LoweringPass : public NVC0LoweringPass
{
public:
   GM107LoweringPass(Program *p) : NVC0LoweringPass(p) {}
private:
   virtual bool visit(Instruction *);

   virtual bool handleManualTXD(TexInstruction *);
   bool handleDFDX(Instruction *);
   bool handlePFETCH(Instruction *);
   bool handlePOPCNT(Instruction *);
   bool handleSUQ(TexInstruction *);
};

class GM107LegalizeSSA : public NVC0LegalizeSSA
{
private:
   virtual bool visit(Instruction *);
   virtual bool visit(Function *);  // fnxf_xiii (2026-12-11): ultimate base uam patch 15

   void handleH2Packs(Function *);  // fnxf_xiii (2026-12-11): ultimate base uam patch 15

   void handlePFETCH(Instruction *);
   void handleLOAD(Instruction *);
};

} // namespace nv50_ir
