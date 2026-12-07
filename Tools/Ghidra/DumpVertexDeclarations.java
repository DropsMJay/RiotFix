// Lists every D3DVERTEXELEMENT9 table of the open program (the tables end with D3DDECL_END: FF 00 00 00 11 00 00 00),
// decoded, with the places that point at each table. The result goes to the console and to a text file in the temp folder.
// Run it once in SufferingTTB.exe and once in SufferingTTB.rfl (Script Manager > Create New Script > Java > paste > Run).
//@category RiotFix
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.Memory;
import ghidra.program.model.symbol.Reference;
import java.io.File;
import java.io.FileWriter;
import java.io.PrintWriter;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public class DumpVertexDeclarations extends GhidraScript {
    static final String[] Types = { "FLOAT1", "FLOAT2", "FLOAT3", "FLOAT4", "D3DCOLOR", "UBYTE4", "SHORT2", "SHORT4", "UBYTE4N", "SHORT2N",
                                    "SHORT4N", "USHORT2N", "USHORT4N", "UDEC3", "DEC3N", "FLOAT16_2", "FLOAT16_4" };
    static final String[] Usages = { "POSITION", "BLENDWEIGHT", "BLENDINDICES", "NORMAL", "PSIZE", "TEXCOORD", "TANGENT", "BINORMAL",
                                     "TESSFACTOR", "POSITIONT", "COLOR", "FOG", "DEPTH", "SAMPLE" };

    @Override
    public void run() throws Exception {
        Memory M = currentProgram.getMemory();
        byte[] Pattern = { (byte) 0xFF, 0, 0, 0, 0x11, 0, 0, 0 };
        byte[] Mask = { (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF };
        File Out = new File(System.getProperty("java.io.tmpdir"), "VertexDeclarations_" + currentProgram.getName() + ".txt");
        PrintWriter W = new PrintWriter(new FileWriter(Out));
        Address At = M.getMinAddress();
        int Tables = 0;
        while (At != null && !monitor.isCancelled()) {
            Address Hit = M.findBytes(At, Pattern, Mask, true, monitor);
            if (Hit == null) break;
            List<String> Elements = new ArrayList<String>();
            Address First = Hit;
            for (int Step = 1; Step <= 16; Step++) {
                Address E;
                byte[] B = new byte[8];
                try {
                    E = Hit.subtract(8L * Step);
                    if (M.getBytes(E, B) != 8) break;
                } catch (Exception X) { break; }
                int Stream = (B[0] & 0xFF) | ((B[1] & 0xFF) << 8);
                int Offset = (B[2] & 0xFF) | ((B[3] & 0xFF) << 8);
                int Type = B[4] & 0xFF, Method = B[5] & 0xFF, Usage = B[6] & 0xFF, Index = B[7] & 0xFF;
                boolean Zero = true;
                for (byte V : B) if (V != 0) Zero = false;
                if (Zero || Stream > 15 || Offset > 255 || Type > 16 || Method != 0 || Usage > 13 || Index > 15) break;
                Elements.add("s" + Stream + "+" + Offset + " " + Types[Type] + " " + Usages[Usage] + Index);
                First = E;
            }
            Collections.reverse(Elements);
            StringBuilder Line = new StringBuilder();
            Line.append(First).append(" (end ").append(Hit).append("): ");
            for (int I = 0; I < Elements.size(); I++) Line.append(I == 0 ? "" : " | ").append(Elements.get(I));
            StringBuilder Uses = new StringBuilder();
            int Shown = 0;
            for (Reference R : currentProgram.getReferenceManager().getReferencesTo(First)) {
                if (Shown++ >= 6) break;
                Function F = getFunctionContaining(R.getFromAddress());
                Uses.append(" from ").append(R.getFromAddress()).append(F != null ? " in " + F.getName() : "");
            }
            if (Shown > 0) Line.append("  <-").append(Uses);
            W.println(Line);
            if (Tables < 400) println(Line.toString());
            Tables++;
            try { At = Hit.add(1); } catch (Exception X) { break; }
        }
        W.close();
        println("tables found: " + Tables + "; the whole list is in " + Out.getAbsolutePath());
    }
}
