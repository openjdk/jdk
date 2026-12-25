/*
 * Copyright (c) 2007, 2026, Oracle and/or its affiliates. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.
 *
 * This code is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * version 2 for more details (a copy is included in the LICENSE file that
 * accompanied this code).
 *
 * You should have received a copy of the GNU General Public License version
 * 2 along with this work; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 * or visit www.oracle.com if you need additional information or have any
 * questions.
 */

#include "memory/allocation.inline.hpp"
#include "opto/addnode.hpp"
#include "opto/c2_globals.hpp"
#include "opto/compile.hpp"
#include "opto/connode.hpp"
#include "opto/convertnode.hpp"
#include "opto/divnode.hpp"
#include "opto/mulnode.hpp"
#include "opto/subnode.hpp"
#include "opto/vectornode.hpp"
#include "utilities/globalDefinitions.hpp"
#include "utilities/powerOfTwo.hpp"

//------------------------------VectorNode--------------------------------------

// Return the vector operator for the specified scalar operation
// and basic type.
int VectorNode::opcode(int sopc, BasicType bt) {
  switch (sopc) {
  case Op_AddI:
    switch (bt) {
    case T_BOOLEAN:
    case T_BYTE:      return Op_AddVB;
    case T_CHAR:
    case T_SHORT:     return Op_AddVS;
    case T_INT:       return Op_AddVI;
    default:          return 0;
    }
  case Op_AddL: return (bt == T_LONG   ? Op_AddVL : 0);
  case Op_AddHF: return (bt == T_SHORT ? Op_AddVHF : 0);
  case Op_AddF: return (bt == T_FLOAT  ? Op_AddVF : 0);
  case Op_AddD: return (bt == T_DOUBLE ? Op_AddVD : 0);

  case Op_SubI:
    switch (bt) {
    case T_BOOLEAN:
    case T_BYTE:   return Op_SubVB;
    case T_CHAR:
    case T_SHORT:  return Op_SubVS;
    case T_INT:    return Op_SubVI;
    default:       return 0;
    }
  case Op_SubL: return (bt == T_LONG   ? Op_SubVL : 0);
  case Op_SubHF: return (bt == T_SHORT ? Op_SubVHF : 0);
  case Op_SubF: return (bt == T_FLOAT  ? Op_SubVF : 0);
  case Op_SubD: return (bt == T_DOUBLE ? Op_SubVD : 0);

  case Op_MulI:
    switch (bt) {
    case T_BOOLEAN:return 0;
    case T_BYTE:   return Op_MulVB;
    case T_CHAR:
    case T_SHORT:  return Op_MulVS;
    case T_INT:    return Op_MulVI;
    default:       return 0;
    }
  case Op_MulL: return (bt == T_LONG ? Op_MulVL : 0);
  case Op_MulHF:
    return (bt == T_SHORT ? Op_MulVHF : 0);
  case Op_MulF:
    return (bt == T_FLOAT ? Op_MulVF : 0);
  case Op_MulD:
    return (bt == T_DOUBLE ? Op_MulVD : 0);
  case Op_FmaD:
    return (bt == T_DOUBLE ? Op_FmaVD : 0);
  case Op_FmaF:
    return (bt == T_FLOAT ? Op_FmaVF : 0);
  case Op_FmaHF:
    return (bt == T_SHORT ? Op_FmaVHF : 0);
  case Op_CMoveF:
    return (bt == T_FLOAT ? Op_VectorBlend : 0);
  case Op_CMoveD:
    return (bt == T_DOUBLE ? Op_VectorBlend : 0);
  case Op_Bool:
    return Op_VectorMaskCmp;
  case Op_DivI:
    switch (bt) {
    case T_BYTE:  return Op_DivVB;
    case T_SHORT: return Op_DivVS;
    case T_INT:   return Op_DivVI;
    default:      return 0;
    }
  case Op_DivL:
    return (bt == T_LONG ? Op_DivVL : 0);
  case Op_DivHF:
    return (bt == T_SHORT ? Op_DivVHF : 0);
  case Op_DivF:
    return (bt == T_FLOAT ? Op_DivVF : 0);
  case Op_DivD:
    return (bt == T_DOUBLE ? Op_DivVD : 0);
  case Op_AbsI:
    switch (bt) {
    case T_BOOLEAN:
    case T_CHAR:  return 0; // abs does not make sense for unsigned
    case T_BYTE:  return Op_AbsVB;
    case T_SHORT: return Op_AbsVS;
    case T_INT:   return Op_AbsVI;
    default:      return 0;
    }
  case Op_AbsL:
    return (bt == T_LONG ? Op_AbsVL : 0);
  case Op_MinI:
    switch (bt) {
    case T_BOOLEAN:
    case T_CHAR:   return 0;
    case T_BYTE:
    case T_SHORT:
    case T_INT:    return Op_MinV;
    default:       return 0;
    }
  case Op_MinL:
    return (bt == T_LONG ? Op_MinV : 0);
  case Op_MinHF:
    return (bt == T_SHORT ? Op_MinVHF : 0);
  case Op_MinF:
    return (bt == T_FLOAT ? Op_MinV : 0);
  case Op_MinD:
    return (bt == T_DOUBLE ? Op_MinV : 0);
  case Op_MaxI:
    switch (bt) {
    case T_BOOLEAN:
    case T_CHAR:   return 0;
    case T_BYTE:
    case T_SHORT:
    case T_INT:    return Op_MaxV;
    default:       return 0;
    }
  case Op_MaxL:
    return (bt == T_LONG ? Op_MaxV : 0);
  case Op_MaxHF:
    return (bt == T_SHORT ? Op_MaxVHF : 0);
  case Op_MaxF:
    return (bt == T_FLOAT ? Op_MaxV : 0);
  case Op_MaxD:
    return (bt == T_DOUBLE ? Op_MaxV : 0);
  case Op_AbsF:
    return (bt == T_FLOAT ? Op_AbsVF : 0);
  case Op_AbsD:
    return (bt == T_DOUBLE ? Op_AbsVD : 0);
  case Op_NegI:
    switch (bt) {
      case T_BYTE:
      case T_SHORT:
      case T_INT: return Op_NegVI;
      default: return 0;
    }
  case Op_NegL:
    return (bt == T_LONG ? Op_NegVL : 0);
  case Op_NegF:
    return (bt == T_FLOAT ? Op_NegVF : 0);
  case Op_NegD:
    return (bt == T_DOUBLE ? Op_NegVD : 0);
  case Op_RoundDoubleMode:
    return (bt == T_DOUBLE ? Op_RoundDoubleModeV : 0);
  case Op_RotateLeft:
    return (is_integral_type(bt) ? Op_RotateLeftV : 0);
  case Op_RotateRight:
    return (is_integral_type(bt) ? Op_RotateRightV : 0);
  case Op_SqrtHF:
    return (bt == T_SHORT ? Op_SqrtVHF : 0);
  case Op_SqrtF:
    return (bt == T_FLOAT ? Op_SqrtVF : 0);
  case Op_SqrtD:
    return (bt == T_DOUBLE ? Op_SqrtVD : 0);
  case Op_RoundF:
    return (bt == T_INT ? Op_RoundVF : 0);
  case Op_RoundD:
    return (bt == T_LONG ? Op_RoundVD : 0);
  case Op_PopCountI:
    return Op_PopCountVI;
  case Op_PopCountL:
    return Op_PopCountVL;
  case Op_ReverseI:
  case Op_ReverseL:
    return (is_integral_type(bt) ? Op_ReverseV : 0);
  case Op_ReverseBytesS:
  case Op_ReverseBytesUS:
    // Subword operations in auto vectorization usually don't have precise info
    // about signedness. But the behavior of reverseBytes for short and
    // char are exactly the same.
    return ((bt == T_SHORT || bt == T_CHAR) ? Op_ReverseBytesV : 0);
  case Op_ReverseBytesI:
    // There is no reverseBytes() in Byte class but T_BYTE may appear
    // in VectorAPI calls. We still use ReverseBytesI for T_BYTE to
    // ensure vector intrinsification succeeds.
    return ((bt == T_INT || bt == T_BYTE) ? Op_ReverseBytesV : 0);
  case Op_ReverseBytesL:
    return (bt == T_LONG ? Op_ReverseBytesV : 0);
  case Op_CompressBits:
    return (bt == T_BYTE || bt == T_SHORT ||
            bt == T_INT  || bt == T_LONG ? Op_CompressBitsV : 0);
  case Op_ExpandBits:
    return (bt == T_BYTE || bt == T_SHORT ||
            bt == T_INT  || bt == T_LONG ? Op_ExpandBitsV : 0);
  case Op_LShiftI:
    switch (bt) {
    case T_BOOLEAN:
    case T_BYTE:   return Op_LShiftVB;
    case T_CHAR:
    case T_SHORT:  return Op_LShiftVS;
    case T_INT:    return Op_LShiftVI;
    default:       return 0;
    }
  case Op_LShiftL:
    return (bt == T_LONG ? Op_LShiftVL : 0);
  case Op_RShiftI:
    switch (bt) {
    case T_BOOLEAN:return Op_URShiftVB; // boolean is unsigned value
    case T_CHAR:   return Op_URShiftVS; // char is unsigned value
    case T_BYTE:   return Op_RShiftVB;
    case T_SHORT:  return Op_RShiftVS;
    case T_INT:    return Op_RShiftVI;
    default:       return 0;
    }
  case Op_RShiftL:
    return (bt == T_LONG ? Op_RShiftVL : 0);
  case Op_URShiftB:
    return (bt == T_BYTE ? Op_URShiftVB : 0);
  case Op_URShiftS:
    return (bt == T_SHORT ? Op_URShiftVS : 0);
  case Op_URShiftI:
    switch (bt) {
    case T_BOOLEAN:return Op_URShiftVB;
    case T_CHAR:   return Op_URShiftVS;
    case T_BYTE:
    case T_SHORT:  return 0; // Vector logical right shift for signed short
                             // values produces incorrect Java result for
                             // negative data because java code should convert
                             // a short value into int value with sign
                             // extension before a shift.
    case T_INT:    return Op_URShiftVI;
    default:       return 0;
    }
  case Op_URShiftL:
    return (bt == T_LONG ? Op_URShiftVL : 0);
  case Op_AndI:
  case Op_AndL:
    return Op_AndV;
  case Op_OrI:
  case Op_OrL:
    return Op_OrV;
  case Op_XorI:
  case Op_XorL:
    return Op_XorV;

  case Op_LoadB:
  case Op_LoadUB:
  case Op_LoadUS:
  case Op_LoadS:
  case Op_LoadI:
  case Op_LoadL:
  case Op_LoadF:
  case Op_LoadD:
    return Op_LoadVector;

  case Op_StoreB:
  case Op_StoreC:
  case Op_StoreI:
  case Op_StoreL:
  case Op_StoreF:
  case Op_StoreD:
    return Op_StoreVector;
  case Op_MulAddS2I:
    return Op_MulAddVS2VI;
  case Op_CountLeadingZerosI:
  case Op_CountLeadingZerosL:
    return Op_CountLeadingZerosV;
  case Op_CountTrailingZerosI:
  case Op_CountTrailingZerosL:
    return Op_CountTrailingZerosV;
  case Op_SignumF:
    return Op_SignumVF;
  case Op_SignumD:
    return Op_SignumVD;
  case Op_ReinterpretS2HF:
  case Op_ReinterpretHF2S:
    return Op_VectorReinterpret;

  default:
    assert(!VectorNode::is_convert_opcode(sopc),
           "Convert node %s should be processed by VectorCastNode::opcode()",
           NodeClassNames[sopc]);
    return 0;  // not handled
  }
}

// Return the scalar opcode for the specified vector opcode and basic type.
// Returns 0 if not handled.
int VectorNode::scalar_opcode(int vopc, BasicType bt) {
  switch (vopc) {
    case Op_AddVB:
    case Op_AddVS:
    case Op_AddVI:
      return Op_AddI;
    case Op_AddVL:
      return Op_AddL;
    case Op_AddVF:
      return Op_AddF;
    case Op_AddVD:
      return Op_AddD;

    case Op_SubVB:
    case Op_SubVS:
    case Op_SubVI:
      return Op_SubI;
    case Op_SubVL:
      return Op_SubL;
    case Op_SubVF:
      return Op_SubF;
    case Op_SubVD:
      return Op_SubD;

    case Op_MulVB:
    case Op_MulVS:
    case Op_MulVI:
      return Op_MulI;
    case Op_MulVL:
      return Op_MulL;
    case Op_MulVF:
      return Op_MulF;
    case Op_MulVD:
      return Op_MulD;

    case Op_DivVB:
    case Op_DivVS:
    case Op_DivVI:
      return Op_DivI;
    case Op_DivVL:
      return Op_DivL;
    case Op_DivVF:
      return Op_DivF;
    case Op_DivVD:
      return Op_DivD;

    case Op_AndV:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR:
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          return Op_AndI;
        case T_LONG:
          return Op_AndL;
        default:
          return 0;
      }

    case Op_OrV:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR:
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          return Op_OrI;
        case T_LONG:
          return Op_OrL;
        default:
          return 0;
      }

    case Op_XorV:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR:
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          return Op_XorI;
        case T_LONG:
          return Op_XorL;
        default:
          return 0;
      }

    case Op_MinV:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR:
          // unsigned, not supported for Min
          return 0;
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          return Op_MinI;
        case T_LONG:
          return Op_MinL;
        case T_FLOAT:
          return Op_MinF;
        case T_DOUBLE:
          return Op_MinD;
        default:
          return 0;
      }

    case Op_MaxV:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR:
          // unsigned, not supported for Max
          return 0;
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          return Op_MaxI;
        case T_LONG:
          return Op_MaxL;
        case T_FLOAT:
          return Op_MaxF;
        case T_DOUBLE:
          return Op_MaxD;
        default:
          return 0;
      }

    case Op_SqrtVD:
      return Op_SqrtD;
    case Op_SqrtVF:
      return Op_SqrtF;

    case Op_FmaVF:
      return Op_FmaF;
    case Op_FmaVD:
      return Op_FmaD;

    default:
      return 0;  // not handled
  }
}

// Limits on vector size (number of elements) for auto-vectorization.
bool VectorNode::vector_size_supported_auto_vectorization(const BasicType bt, int size) {
  return Matcher::max_vector_size_auto_vectorization(bt) >= size &&
         Matcher::min_vector_size(bt) <= size;
}

// Also used to check if the code generator
// supports the vector operation.
bool VectorNode::implemented(int opc, uint vlen, BasicType bt) {
  if (is_java_primitive(bt) &&
      (vlen > 1) && is_power_of_2(vlen) &&
      vector_size_supported_auto_vectorization(bt, vlen)) {
    int vopc = VectorNode::opcode(opc, bt);
    // For rotate operation we will do a lazy de-generation into
    // OrV/LShiftV/URShiftV pattern if the target does not support
    // vector rotation instruction.
    if (VectorNode::is_vector_rotate(vopc)) {
      return is_vector_rotate_supported(vopc, vlen, bt);
    }
    if (VectorNode::is_vector_integral_negate(vopc)) {
      return is_vector_integral_negate_supported(vopc, vlen, bt, false);
    }
    return vopc > 0 && Matcher::match_rule_supported_auto_vectorization(vopc, vlen, bt);
  }
  return false;
}

bool VectorNode::is_maskall_type(const TypeLong* type, int vlen) {
  assert(type != nullptr, "type must not be null");
  if (!type->is_con()) {
    return false;
  }
  jlong mask = (-1ULL >> (64 - vlen));
  jlong bit = type->get_con() & mask;
  return bit == 0 || bit == mask;
}

bool VectorNode::is_muladds2i(const Node* n) {
  return n->Opcode() == Op_MulAddS2I;
}

bool VectorNode::is_unpredicated_vector_long_multiply(const Node* n) {
  return n->Opcode() == Op_MulVL && !n->is_predicated_vector();
}

bool VectorNode::is_vector_long_mul_or_muladdsub(const Node* n) {
  return is_vector_long_multiply_addsub(n) || is_unpredicated_vector_long_multiply(n);
}

bool VectorNode::phi_has_vector_long_mul_or_muladdsub_input(Node* n) {
  if (!n->is_Phi()) {
    return false;
  }

  for (uint i = 1; i < n->req(); i++) {
    if (VectorNode::is_vector_long_mul_or_muladdsub(n->in(i))) {
      return true;
    }
  }

  return false;
}

bool VectorNode::is_vector_long_multiply_addsub(const Node* n) {
  if (n->Opcode() != Op_SubVL && n->Opcode() != Op_AddVL) {
    return false;
  }

  Node* in1 = nullptr;
  Node* in2 = nullptr;
  if (n->is_predicated_vector()) {
    // Masked AD rules use (AddVL/SubVL (Binary src1 src2) pg).
    assert(n->in(1)->Opcode() == Op_Binary, "");
    in1 = n->in(1)->in(1);
    in2 = n->in(1)->in(2);
  } else {
    in1 = n->in(1);
    in2 = n->in(2);
  }

  if (is_unpredicated_vector_long_multiply(in2)) {
    return true;
  }

  // AddVL is commutative.
  if (n->Opcode() == Op_AddVL && !n->is_predicated_vector() &&
      is_unpredicated_vector_long_multiply(in1)) {
    return true;
  }

  return false;
}

bool VectorNode::is_roundopD(Node* n) {
  return n->Opcode() == Op_RoundDoubleMode;
}

bool VectorNode::is_vector_rotate_supported(int vopc, uint vlen, BasicType bt) {
  assert(VectorNode::is_vector_rotate(vopc), "wrong opcode");

  // If target defines vector rotation patterns then no
  // need for degeneration.
  if (Matcher::match_rule_supported_vector(vopc, vlen, bt)) {
    return true;
  }

  // If target does not support variable shift operations then no point
  // in creating a rotate vector node since it will not be disintegratable.
  // Adding a pessimistic check to avoid complex pattern matching which
  // may not be full proof.
  if (!Matcher::supports_vector_variable_shifts()) {
     return false;
  }

  // Validate existence of nodes created in case of rotate degeneration.
  switch (bt) {
    case T_INT:
      return Matcher::match_rule_supported_vector(Op_OrV,       vlen, bt) &&
             Matcher::match_rule_supported_vector(Op_LShiftVI,  vlen, bt) &&
             Matcher::match_rule_supported_vector(Op_URShiftVI, vlen, bt);
    case T_LONG:
      return Matcher::match_rule_supported_vector(Op_OrV,       vlen, bt) &&
             Matcher::match_rule_supported_vector(Op_LShiftVL,  vlen, bt) &&
             Matcher::match_rule_supported_vector(Op_URShiftVL, vlen, bt);
    default:
      return false;
  }
}

bool VectorNode::should_degenerate_vector_rotate(VectorNode* rotate) {
  const int vopc = rotate->Opcode();
  assert(VectorNode::is_vector_rotate(vopc), "wrong opcode");

  const uint vlen = rotate->length();
  const BasicType bt = rotate->vect_type()->element_basic_type();
  const bool rotate_supported = rotate->is_predicated_vector() ?
                                (Matcher::has_predicated_vectors() &&
                                 Matcher::match_rule_supported_vector_masked(vopc, vlen, bt)) :
                                Matcher::match_rule_supported_vector(vopc, vlen, bt);
  return (!rotate->in(2)->is_Con() && !Matcher::supports_vector_variable_rotates()) ||
         !rotate_supported;
}

// Check whether the architecture supports the vector negate instructions. If not, then check
// whether the alternative vector nodes used to implement vector negation are supported.
// Return false if neither of them is supported.
bool VectorNode::is_vector_integral_negate_supported(int opc, uint vlen, BasicType bt, bool use_predicate) {
  if (!use_predicate) {
    // Check whether the NegVI/L is supported by the architecture.
    if (Matcher::match_rule_supported_vector(opc, vlen, bt)) {
      return true;
    }
    // Negate is implemented with "(SubVI/L (ReplicateI/L 0) src)", if NegVI/L is not supported.
    int sub_opc = (bt == T_LONG) ? Op_SubL : Op_SubI;
    if (Matcher::match_rule_supported_vector(VectorNode::opcode(sub_opc, bt), vlen, bt) &&
        Matcher::match_rule_supported_vector(Op_Replicate, vlen, bt)) {
      return true;
    }
  } else {
    // Check whether the predicated NegVI/L is supported by the architecture.
    if (Matcher::match_rule_supported_vector_masked(opc, vlen, bt)) {
      return true;
    }
    // Predicated negate is implemented with "(AddVI/L (XorV src (ReplicateI/L -1)) (ReplicateI/L 1))",
    // if predicated NegVI/L is not supported.
    int add_opc = (bt == T_LONG) ? Op_AddL : Op_AddI;
    if (Matcher::match_rule_supported_vector_masked(Op_XorV, vlen, bt) &&
        Matcher::match_rule_supported_vector_masked(VectorNode::opcode(add_opc, bt), vlen, bt) &&
        Matcher::match_rule_supported_vector(Op_Replicate, vlen, bt)) {
      return true;
    }
  }
  return false;
}

bool VectorNode::is_populate_index_supported(BasicType bt) {
  int vlen = Matcher::max_vector_size(bt);
  return Matcher::match_rule_supported_vector(Op_PopulateIndex, vlen, bt);
}

bool VectorNode::is_shift_opcode(int opc) {
  switch (opc) {
  case Op_LShiftI:
  case Op_LShiftL:
  case Op_RShiftI:
  case Op_RShiftL:
  case Op_URShiftB:
  case Op_URShiftS:
  case Op_URShiftI:
  case Op_URShiftL:
    return true;
  default:
    return false;
  }
}

// Vector unsigned right shift for signed subword types behaves differently
// from Java Spec. But when the shift amount is a constant not greater than
// the number of sign extended bits, the unsigned right shift can be
// vectorized to a signed right shift.
bool VectorNode::can_use_RShiftI_instead_of_URShiftI(Node* n, BasicType bt) {
  if (n->Opcode() != Op_URShiftI) {
    return false;
  }
  Node* in2 = n->in(2);
  if (!in2->is_Con()) {
    return false;
  }
  jint cnt = in2->get_int();
  // Only when shift amount is not greater than number of sign extended
  // bits (16 for short and 24 for byte), unsigned shift right on signed
  // subword types can be vectorized as vector signed shift.
  if ((bt == T_BYTE && cnt <= 24) || (bt == T_SHORT && cnt <= 16)) {
    return true;
  }
  return false;
}

bool VectorNode::is_convert_opcode(int opc) {
  switch (opc) {
    case Op_ConvI2F:
    case Op_ConvL2D:
    case Op_ConvF2I:
    case Op_ConvD2L:
    case Op_ConvI2D:
    case Op_ConvL2F:
    case Op_ConvL2I:
    case Op_ConvI2L:
    case Op_ConvF2L:
    case Op_ConvD2F:
    case Op_ConvF2D:
    case Op_ConvD2I:
    case Op_ConvF2HF:
    case Op_ConvHF2F:
      return true;
    default:
      return false;
  }
}

bool VectorNode::is_minmax_opcode(int opc) {
  return opc == Op_MinI || opc == Op_MaxI;
}

bool VectorNode::is_shift(Node* n) {
  return is_shift_opcode(n->Opcode());
}

bool VectorNode::is_rotate_opcode(int opc) {
  switch (opc) {
  case Op_RotateRight:
  case Op_RotateLeft:
    return true;
  default:
    return false;
  }
}

bool VectorNode::is_scalar_rotate(Node* n) {
  return is_rotate_opcode(n->Opcode());
}

bool VectorNode::is_vshift_cnt_opcode(int opc) {
  switch (opc) {
  case Op_LShiftCntV:
  case Op_RShiftCntV:
    return true;
  default:
    return false;
  }
}

bool VectorNode::is_vshift_cnt(Node* n) {
  return is_vshift_cnt_opcode(n->Opcode());
}

// [Start, end) half-open range defining which operands are vectors
void VectorNode::vector_operands(Node* n, uint* start, uint* end) {
  switch (n->Opcode()) {
  case Op_LoadB:   case Op_LoadUB:
  case Op_LoadS:   case Op_LoadUS:
  case Op_LoadI:   case Op_LoadL:
  case Op_LoadF:   case Op_LoadD:
  case Op_LoadP:   case Op_LoadN:
    *start = 0;
    *end   = 0; // no vector operands
    break;
  case Op_StoreB:  case Op_StoreC:
  case Op_StoreI:  case Op_StoreL:
  case Op_StoreF:  case Op_StoreD:
  case Op_StoreP:  case Op_StoreN:
    *start = MemNode::ValueIn;
    *end   = MemNode::ValueIn + 1; // 1 vector operand
    break;
  case Op_LShiftI:  case Op_LShiftL:
  case Op_RShiftI:  case Op_RShiftL:
  case Op_URShiftI: case Op_URShiftL:
  case Op_RoundDoubleMode:
    *start = 1;
    *end   = 2; // 1 vector operand
    break;
  case Op_RotateLeft:
  case Op_RotateRight:
    // Rotate shift could have 1 or 2 vector operand(s), depending on
    // whether shift distance is a supported constant or not.
    *start = 1;
    *end   = (n->is_Con() && Matcher::supports_vector_constant_rotates(n->get_int())) ? 2 : 3;
    break;
  case Op_AddI: case Op_AddL: case Op_AddHF: case Op_AddF: case Op_AddD:
  case Op_SubI: case Op_SubL: case Op_SubHF: case Op_SubF: case Op_SubD:
  case Op_MulI: case Op_MulL: case Op_MulHF: case Op_MulF: case Op_MulD:
  case Op_DivI: case Op_DivL: case Op_DivHF: case Op_DivF: case Op_DivD:
  case Op_AndI: case Op_AndL:
  case Op_OrI:  case Op_OrL:
  case Op_XorI: case Op_XorL:
  case Op_MulAddS2I:
    *start = 1;
    *end   = 3; // 2 vector operands
    break;
  case Op_FmaD:
  case Op_FmaF:
  case Op_FmaHF:
    *start = 1;
    *end   = 4; // 3 vector operands
    break;
  default:
    *start = 1;
    *end   = n->req(); // default is all operands
  }
}

VectorNode* VectorNode::make_mask_node(int vopc, Node* n1, Node* n2, uint vlen, BasicType bt) {
  guarantee(vopc > 0, "vopc must be > 0");
  const TypeVect* vmask_type = TypeVect::makemask(bt, vlen);
  switch (vopc) {
    case Op_AndV:
      if (Matcher::match_rule_supported_vector_masked(Op_AndVMask, vlen, bt)) {
        return new AndVMaskNode(n1, n2, vmask_type);
      }
      return new AndVNode(n1, n2, vmask_type);
    case Op_OrV:
      if (Matcher::match_rule_supported_vector_masked(Op_OrVMask, vlen, bt)) {
        return new OrVMaskNode(n1, n2, vmask_type);
      }
      return new OrVNode(n1, n2, vmask_type);
    case Op_XorV:
      if (Matcher::match_rule_supported_vector_masked(Op_XorVMask, vlen, bt)) {
        return new XorVMaskNode(n1, n2, vmask_type);
      }
      return new XorVNode(n1, n2, vmask_type);
    default:
      fatal("Unsupported mask vector creation for '%s'", NodeClassNames[vopc]);
      return nullptr;
  }
}

// Make a vector node for unary or binary operation
VectorNode* VectorNode::make(int vopc, Node* n1, Node* n2, const TypeVect* vt, bool is_mask, bool is_var_shift, bool is_unsigned) {
  // This method should not be called for unimplemented vectors.
  guarantee(vopc > 0, "vopc must be > 0");

  if (is_mask) {
    return make_mask_node(vopc, n1, n2, vt->length(), vt->element_basic_type());
  }

  switch (vopc) {
  case Op_AddVB:  return new AddVBNode(n1, n2, vt);
  case Op_AddVHF: return new AddVHFNode(n1, n2, vt);
  case Op_AddVS:  return new AddVSNode(n1, n2, vt);
  case Op_AddVI:  return new AddVINode(n1, n2, vt);
  case Op_AddVL:  return new AddVLNode(n1, n2, vt);
  case Op_AddVF:  return new AddVFNode(n1, n2, vt);
  case Op_AddVD:  return new AddVDNode(n1, n2, vt);

  case Op_SubVB:  return new SubVBNode(n1, n2, vt);
  case Op_SubVS:  return new SubVSNode(n1, n2, vt);
  case Op_SubVI:  return new SubVINode(n1, n2, vt);
  case Op_SubVL:  return new SubVLNode(n1, n2, vt);
  case Op_SubVHF: return new SubVHFNode(n1, n2, vt);
  case Op_SubVF:  return new SubVFNode(n1, n2, vt);
  case Op_SubVD:  return new SubVDNode(n1, n2, vt);

  case Op_MulVB:  return new MulVBNode(n1, n2, vt);
  case Op_MulVS:  return new MulVSNode(n1, n2, vt);
  case Op_MulVI:  return new MulVINode(n1, n2, vt);
  case Op_MulVL:  return new MulVLNode(n1, n2, vt);
  case Op_MulVHF: return new MulVHFNode(n1, n2, vt);
  case Op_MulVF:  return new MulVFNode(n1, n2, vt);
  case Op_MulVD:  return new MulVDNode(n1, n2, vt);

  case Op_DivVB:  return new DivVBNode(n1, n2, vt);
  case Op_DivVS:  return new DivVSNode(n1, n2, vt);
  case Op_DivVI:  return new DivVINode(n1, n2, vt);
  case Op_DivVL:  return new DivVLNode(n1, n2, vt);
  case Op_DivVHF: return new DivVHFNode(n1, n2, vt);
  case Op_DivVF:  return new DivVFNode(n1, n2, vt);
  case Op_DivVD:  return new DivVDNode(n1, n2, vt);

  case Op_MinV: return new MinVNode(n1, n2, vt);
  case Op_MaxV: return new MaxVNode(n1, n2, vt);
  case Op_MinVHF: return new MinVHFNode(n1, n2, vt);
  case Op_MaxVHF: return new MaxVHFNode(n1, n2, vt);

  case Op_AbsVF: return new AbsVFNode(n1, vt);
  case Op_AbsVD: return new AbsVDNode(n1, vt);
  case Op_AbsVB: return new AbsVBNode(n1, vt);
  case Op_AbsVS: return new AbsVSNode(n1, vt);
  case Op_AbsVI: return new AbsVINode(n1, vt);
  case Op_AbsVL: return new AbsVLNode(n1, vt);

  case Op_NegVI: return new NegVINode(n1, vt);
  case Op_NegVL: return new NegVLNode(n1, vt);
  case Op_NegVF: return new NegVFNode(n1, vt);
  case Op_NegVD: return new NegVDNode(n1, vt);

  case Op_ReverseV: return new ReverseVNode(n1, vt);
  case Op_ReverseBytesV: return new ReverseBytesVNode(n1, vt);

  case Op_SqrtVHF : return new SqrtVHFNode(n1, vt);
  case Op_SqrtVF  : return new SqrtVFNode(n1, vt);
  case Op_SqrtVD  : return new SqrtVDNode(n1, vt);

  case Op_RoundVF: return new RoundVFNode(n1, vt);
  case Op_RoundVD: return new RoundVDNode(n1, vt);

  case Op_PopCountVI: return new PopCountVINode(n1, vt);
  case Op_PopCountVL: return new PopCountVLNode(n1, vt);
  case Op_RotateLeftV: return new RotateLeftVNode(n1, n2, vt);
  case Op_RotateRightV: return new RotateRightVNode(n1, n2, vt);

  case Op_LShiftVB: return new LShiftVBNode(n1, n2, vt, is_var_shift);
  case Op_LShiftVS: return new LShiftVSNode(n1, n2, vt, is_var_shift);
  case Op_LShiftVI: return new LShiftVINode(n1, n2, vt, is_var_shift);
  case Op_LShiftVL: return new LShiftVLNode(n1, n2, vt, is_var_shift);

  case Op_RShiftVB: return new RShiftVBNode(n1, n2, vt, is_var_shift);
  case Op_RShiftVS: return new RShiftVSNode(n1, n2, vt, is_var_shift);
  case Op_RShiftVI: return new RShiftVINode(n1, n2, vt, is_var_shift);
  case Op_RShiftVL: return new RShiftVLNode(n1, n2, vt, is_var_shift);

  case Op_UMinV: return new UMinVNode(n1, n2, vt);
  case Op_UMaxV: return new UMaxVNode(n1, n2, vt);

  case Op_URShiftVB: return new URShiftVBNode(n1, n2, vt, is_var_shift);
  case Op_URShiftVS: return new URShiftVSNode(n1, n2, vt, is_var_shift);
  case Op_URShiftVI: return new URShiftVINode(n1, n2, vt, is_var_shift);
  case Op_URShiftVL: return new URShiftVLNode(n1, n2, vt, is_var_shift);

  case Op_LShiftCntV: return new LShiftCntVNode(n1, vt);
  case Op_RShiftCntV: return new RShiftCntVNode(n1, vt);

  case Op_AndV: return new AndVNode(n1, n2, vt);
  case Op_OrV:  return new OrVNode (n1, n2, vt);
  case Op_XorV: return new XorVNode(n1, n2, vt);

  case Op_RoundDoubleModeV: return new RoundDoubleModeVNode(n1, n2, vt);

  case Op_MulAddVS2VI: return new MulAddVS2VINode(n1, n2, vt);

  case Op_ExpandV: return new ExpandVNode(n1, n2, vt);
  case Op_CompressV: return new CompressVNode(n1, n2, vt);
  case Op_CompressM: assert(n1 == nullptr, ""); return new CompressMNode(n2, vt);
  case Op_CompressBitsV: return new CompressBitsVNode(n1, n2, vt);
  case Op_ExpandBitsV: return new ExpandBitsVNode(n1, n2, vt);
  case Op_CountLeadingZerosV: return new CountLeadingZerosVNode(n1, vt);
  case Op_CountTrailingZerosV: return new CountTrailingZerosVNode(n1, vt);

  case Op_SaturatingAddV: return new SaturatingAddVNode(n1, n2, vt, is_unsigned);
  case Op_SaturatingSubV: return new SaturatingSubVNode(n1, n2, vt, is_unsigned);

  case Op_VectorCastB2X:  return new VectorCastB2XNode(n1, vt);
  case Op_VectorCastS2X:  return new VectorCastS2XNode(n1, vt);
  case Op_VectorCastI2X:  return new VectorCastI2XNode(n1, vt);
  case Op_VectorCastL2X:  return new VectorCastL2XNode(n1, vt);
  case Op_VectorCastF2X:  return new VectorCastF2XNode(n1, vt);
  case Op_VectorCastD2X:  return new VectorCastD2XNode(n1, vt);
  case Op_VectorUCastB2X: return new VectorUCastB2XNode(n1, vt);
  case Op_VectorUCastS2X: return new VectorUCastS2XNode(n1, vt);
  case Op_VectorUCastI2X: return new VectorUCastI2XNode(n1, vt);
  case Op_VectorCastHF2F: return new VectorCastHF2FNode(n1, vt);
  case Op_VectorCastF2HF: return new VectorCastF2HFNode(n1, vt);

  default:
    fatal("Missed vector creation for '%s'", NodeClassNames[vopc]);
    return nullptr;
  }
}

// Return the vector version of a scalar binary operation node.
VectorNode* VectorNode::make(int opc, Node* n1, Node* n2, uint vlen, BasicType bt, bool is_var_shift) {
  const TypeVect* vt = TypeVect::make(bt, vlen);
  int vopc = VectorNode::opcode(opc, bt);
  // This method should not be called for unimplemented vectors.
  guarantee(vopc > 0, "Vector for '%s' is not implemented", NodeClassNames[opc]);
  return make(vopc, n1, n2, vt, false, is_var_shift);
}

// Make a vector node for ternary operation
VectorNode* VectorNode::make(int vopc, Node* n1, Node* n2, Node* n3, const TypeVect* vt) {
  // This method should not be called for unimplemented vectors.
  guarantee(vopc > 0, "vopc must be > 0");
  switch (vopc) {
  case Op_FmaVD: return new FmaVDNode(n1, n2, n3, vt);
  case Op_FmaVF: return new FmaVFNode(n1, n2, n3, vt);
  case Op_FmaVHF: return new FmaVHFNode(n1, n2, n3, vt);
  case Op_SelectFromTwoVector: return new SelectFromTwoVectorNode(n1, n2, n3, vt);
  case Op_SignumVD: return new SignumVDNode(n1, n2, n3, vt);
  case Op_SignumVF: return new SignumVFNode(n1, n2, n3, vt);
  case Op_VectorBlend: return new VectorBlendNode(n1, n2, n3);
  case Op_VectorBitwiseBlend: return new VectorBitwiseBlendNode(n1, n2, n3, vt);
  default:
    fatal("Missed vector creation for '%s'", NodeClassNames[vopc]);
    return nullptr;
  }
}

// Return the vector version of a scalar ternary operation node.
VectorNode* VectorNode::make(int opc, Node* n1, Node* n2, Node* n3, uint vlen, BasicType bt) {
  const TypeVect* vt = TypeVect::make(bt, vlen);
  int vopc = VectorNode::opcode(opc, bt);
  // This method should not be called for unimplemented vectors.
  guarantee(vopc > 0, "Vector for '%s' is not implemented", NodeClassNames[opc]);
  return make(vopc, n1, n2, n3, vt);
}

// Scalar promotion
VectorNode* VectorNode::scalar2vector(Node* s, uint vlen, BasicType bt, bool is_mask) {
  if (is_mask && Matcher::match_rule_supported_vector(Op_MaskAll, vlen, bt)) {
    const TypeVect* vt = TypeVect::make(bt, vlen, true);
    return new MaskAllNode(s, vt);
  }

  const TypeVect* vt = TypeVect::make(bt, vlen);
  return new ReplicateNode(s, vt);
}

VectorNode* VectorNode::shift_count(int opc, Node* cnt, uint vlen, BasicType bt) {
  int vopc = VectorNode::shift_count_opcode(opc);
  const TypeVect* vt = TypeVect::make(bt, vlen);
  return VectorNode::make(vopc, cnt, nullptr, vt);
}

int VectorNode::shift_count_opcode(int opc) {
  switch (opc) {
  case Op_LShiftI:
  case Op_LShiftL:
    return Op_LShiftCntV;
  case Op_RShiftI:
  case Op_RShiftL:
  case Op_URShiftB:
  case Op_URShiftS:
  case Op_URShiftI:
  case Op_URShiftL:
    return Op_RShiftCntV;
  default:
    fatal("Node class '%s' is not supported for shift count", NodeClassNames[opc]);
    return -1;
  }
}

bool VectorNode::is_vector_rotate(int opc) {
  switch (opc) {
  case Op_RotateLeftV:
  case Op_RotateRightV:
    return true;
  default:
    return false;
  }
}

bool VectorNode::is_vector_integral_negate(int opc) {
  return opc == Op_NegVI || opc == Op_NegVL;
}

bool VectorNode::is_vector_shift(int opc) {
  assert(opc > _last_machine_leaf && opc < _last_opcode, "invalid opcode");
  switch (opc) {
  case Op_LShiftVB:
  case Op_LShiftVS:
  case Op_LShiftVI:
  case Op_LShiftVL:
  case Op_RShiftVB:
  case Op_RShiftVS:
  case Op_RShiftVI:
  case Op_RShiftVL:
  case Op_URShiftVB:
  case Op_URShiftVS:
  case Op_URShiftVI:
  case Op_URShiftVL:
    return true;
  default:
    return false;
  }
}

bool VectorNode::is_vector_shift_count(int opc) {
  assert(opc > _last_machine_leaf && opc < _last_opcode, "invalid opcode");
  switch (opc) {
  case Op_RShiftCntV:
  case Op_LShiftCntV:
    return true;
  default:
    return false;
  }
}

static bool is_con(Node* n, long con) {
  if (n->is_Con()) {
    const Type* t = n->bottom_type();
    if (t->is_int() && t->as_int()->get_con() == (int)con) {
      return true;
    }
    if (t->is_long() && t->as_long()->get_con() == con) {
      return true;
    }
  }
  return false;
}

// Return true if every bit in this vector is 1.
bool VectorNode::is_all_ones_vector(Node* n) {
  switch (n->Opcode()) {
  case Op_Replicate:
    return is_integral_type(n->bottom_type()->as_vect()->element_basic_type()) &&
           is_con(n->in(1), -1);
  case Op_MaskAll:
    return is_con(n->in(1), -1);
  default:
    return false;
  }
}

// Return true if every bit in this vector is 0.
bool VectorNode::is_all_zeros_vector(Node* n) {
  switch (n->Opcode()) {
  case Op_Replicate:
    return is_integral_type(n->bottom_type()->as_vect()->element_basic_type()) &&
           is_con(n->in(1), 0);
  case Op_MaskAll:
    return is_con(n->in(1), 0);
  default:
    return false;
  }
}

bool VectorNode::is_vector_bitwise_not_pattern(Node* n) {
  if (n->Opcode() == Op_XorV) {
    return is_all_ones_vector(n->in(1)) ||
           is_all_ones_vector(n->in(2));
  }
  return false;
}

bool VectorNode::is_vectormask_bitwise_not_pattern(Node* n) {
  if (n->Opcode() == Op_XorVMask) {
    return is_all_ones_vector(n->in(1)) ||
           is_all_ones_vector(n->in(2));
  }
  return false;
}

bool VectorNode::is_reinterpret_opcode(int opc) {
  switch (opc) {
    case Op_MoveF2I:
    case Op_MoveD2L:
    case Op_MoveL2D:
    case Op_MoveI2F:
    case Op_ReinterpretHF2S:
    case Op_ReinterpretS2HF:
      return true;
    default:
      return false;
  }
}

bool VectorNode::is_scalar_unary_op_with_equal_input_and_output_types(int opc) {
  switch (opc) {
    case Op_SqrtHF:
    case Op_SqrtF:
    case Op_SqrtD:
    case Op_AbsF:
    case Op_AbsD:
    case Op_AbsI:
    case Op_AbsL:
    case Op_NegF:
    case Op_NegD:
    case Op_RoundF:
    case Op_RoundD:
    case Op_ReverseBytesI:
    case Op_ReverseBytesL:
    case Op_ReverseBytesUS:
    case Op_ReverseBytesS:
    case Op_ReverseI:
    case Op_ReverseL:
    case Op_PopCountI:
    case Op_CountLeadingZerosI:
    case Op_CountTrailingZerosI:
      return true;
    default:
      return false;
  }
}


// Java API for Long.bitCount/numberOfLeadingZeros/numberOfTrailingZeros
// returns int type, but Vector API for them returns long type. To unify
// the implementation in backend, AutoVectorization splits the vector
// implementation for Java API into an execution node with long type plus
// another node converting long to int.
bool VectorNode::is_scalar_op_that_returns_int_but_vector_op_returns_long(int opc) {
  switch (opc) {
    case Op_PopCountL:
    case Op_CountLeadingZerosL:
    case Op_CountTrailingZerosL:
      return true;
    default:
      return false;
  }
}

// Idealize vector operations whose vector size is less than the hardware supported
// max vector size. Generate a vector mask for the operation. Lanes with indices
// inside of the vector size are set to true, while the remaining lanes are set to
// false. Returns the corresponding masked vector node.
static Node* ideal_partial_operations(PhaseGVN* phase, Node* node, const TypeVect* vt) {
  if (!Matcher::vector_needs_partial_operations(node, vt)) {
    return nullptr;
  }

  int vopc = node->Opcode();
  uint vlen = vt->length();
  BasicType bt = vt->element_basic_type();
  assert(Matcher::match_rule_supported_vector_masked(vopc, vlen, bt),
         "The masked feature is required for the vector operation");
  assert(Matcher::match_rule_supported_vector(Op_VectorMaskGen, vlen, bt),
         "'VectorMaskGen' is required to generate a vector mask");

  // Generate a vector mask, with lanes inside of the vector length set to true.
  Node* length = phase->transform(new ConvI2LNode(phase->makecon(TypeInt::make(vlen))));
  Node* mask = phase->transform(VectorMaskGenNode::make(length, bt, vlen));

  // Generate the related masked op for vector load/store/load_gather/store_scatter.
  // Or append the mask to the vector op's input list by default.
  switch(vopc) {
  case Op_LoadVector:
    return new LoadVectorMaskedNode(node->in(0), node->in(1), node->in(2),
                                    node->as_LoadVector()->in_adr_type(), vt, mask,
                                    node->as_LoadVector()->control_dependency());
  case Op_LoadVectorGather:
    return new LoadVectorGatherMaskedNode(node->in(0), node->in(1), node->in(2),
                                          node->as_LoadVector()->in_adr_type(), vt,
                                          node->in(3), mask);
  case Op_StoreVector:
    return new StoreVectorMaskedNode(node->in(0), node->in(1), node->in(2), node->in(3),
                                     node->as_StoreVector()->in_adr_type(), mask);
  case Op_StoreVectorScatter:
    return new StoreVectorScatterMaskedNode(node->in(0), node->in(1), node->in(2),
                                            node->as_StoreVector()->in_adr_type(),
                                            node->in(3), node->in(4), mask);
  default:
    // Add the mask as an additional input to the original vector node by default.
    // This is used for almost all the vector nodes.
    node->add_req(mask);
    node->add_flag(Node::Flag_is_predicated_vector);
    return node;
  }
}

// Check if the vector operation is commutative (assuming that it is not predicated/masked).
static bool is_commutative_vector_operation(int opcode) {
  switch(opcode) {
    case Op_AddVB:
    case Op_AddVS:
    case Op_AddVI:
    case Op_AddVL:
    case Op_AddVF:
    case Op_AddVD:

    case Op_MulVB:
    case Op_MulVS:
    case Op_MulVI:
    case Op_MulVL:
    case Op_MulVF:
    case Op_MulVD:

    case Op_MaxV:
    case Op_MinV:
    case Op_XorV:
    case Op_OrV:
    case Op_AndV:
    case Op_UMinV:
    case Op_UMaxV:

    case Op_AndVMask:
    case Op_OrVMask:
    case Op_XorVMask:

    case Op_SaturatingAddV:
      return true;
    default:
      return false;
  }
}

bool VectorNode::is_associative_and_commutative_vector_operation(int opcode) {
  switch (opcode) {
    case Op_AddVB:
    case Op_AddVS:
    case Op_AddVI:
    case Op_AddVL:
    case Op_MulVB:
    case Op_MulVS:
    case Op_MulVI:
    case Op_MulVL:
    case Op_MaxV:
    case Op_MinV:
    case Op_UMinV:
    case Op_UMaxV:
    case Op_XorV:
    case Op_OrV:
    case Op_AndV:
    case Op_AndVMask:
    case Op_OrVMask:
    case Op_XorVMask:
      return true;
    default:
      return false;
  }
}

bool VectorNode::should_swap_inputs_to_help_global_value_numbering() {
  // Predicated vector operations are sensitive to ordering of inputs.
  // When the mask corresponding to a vector lane is false then
  // the result of the operation is corresponding lane of its first operand.
  //   i.e. RES = VEC1.lanewise(OPER, VEC2, MASK) is semantically equivalent to
  //        RES = BLEND(VEC1, VEC1.lanewise(OPER, VEC2), MASK)
  if (is_predicated_vector()) {
    return false;
  }

  if (is_commutative_vector_operation(Opcode())) {
    assert(req() == 3, "Must be a binary operation");
    // For non-predicated commutative operations, sort the inputs in
    // increasing order of node indices.
    if (in(1)->_idx > in(2)->_idx) {
      return true;
    }
  }

  return false;
}

// Check whether we can push this vector op through replicate (all inputs are Replicate).
bool VectorNode::can_push_through_replicate(BasicType bt) {
  if (scalar_opcode(Opcode(), bt) == 0) {
    return false;
  }

  // Skip over predicated vector operations for now, for masked lanes we preserve
  // destination/first source vector contents.
  if (is_predicated_vector()) {
    return false;
  }

  for (uint i = 1; i < req(); i++) {
    if (in(i)->Opcode() != Op_Replicate) {
      return false;
    }
  }
  return true;
}

Node* VectorNode::make_scalar(Compile* c, int vopc, BasicType bt, Node* control, Node* in1, Node* in2, Node* in3) {
  int sopc = scalar_opcode(vopc, bt);
  assert(sopc != 0, "unhandled vector opcode %s", NodeClassNames[vopc]);
  assert(opcode(sopc, bt) == vopc, "scalar_opcode and opcode must agree for %s", NodeClassNames[vopc]);
  switch (sopc) {
    case Op_AddI:
      return new AddINode(in1, in2);
    case Op_AddL:
      return new AddLNode(in1, in2);
    case Op_AddF:
      return new AddFNode(in1, in2);
    case Op_AddD:
      return new AddDNode(in1, in2);
    case Op_MulI:
      return new MulINode(in1, in2);
    case Op_MulL:
      return new MulLNode(in1, in2);
    case Op_MulF:
      return new MulFNode(in1, in2);
    case Op_MulD:
      return new MulDNode(in1, in2);
    case Op_AndI:
      return new AndINode(in1, in2);
    case Op_AndL:
      return new AndLNode(in1, in2);
    case Op_DivI:
      return new DivINode(control, in1, in2);
    case Op_DivL:
      return new DivLNode(control, in1, in2);
    case Op_DivF:
      return new DivFNode(control, in1, in2);
    case Op_DivD:
      return new DivDNode(control, in1, in2);
    case Op_OrI:
      return new OrINode(in1, in2);
    case Op_OrL:
      return new OrLNode(in1, in2);
    case Op_XorI:
      return new XorINode(in1, in2);
    case Op_XorL:
      return new XorLNode(in1, in2);
    case Op_SubI:
      return new SubINode(in1, in2);
    case Op_SubL:
      return new SubLNode(in1, in2);
    case Op_SubF:
      return new SubFNode(in1, in2);
    case Op_SubD:
      return new SubDNode(in1, in2);
    case Op_MinI:
      return new MinINode(in1, in2);
    case Op_MinL:
      return new MinLNode(c, in1, in2);
    case Op_MinF:
      return new MinFNode(in1, in2);
    case Op_MinD:
      return new MinDNode(in1, in2);
    case Op_MaxI:
      return new MaxINode(in1, in2);
    case Op_MaxL:
      return new MaxLNode(c, in1, in2);
    case Op_MaxF:
      return new MaxFNode(in1, in2);
    case Op_MaxD:
      return new MaxDNode(in1, in2);
    case Op_SqrtF:
      return new SqrtFNode(c, control, in1);
    case Op_SqrtD:
      return new SqrtDNode(c, control, in1);
    case Op_FmaF:
      return new FmaFNode(in1, in2, in3);
    case Op_FmaD:
      return new FmaDNode(in1, in2, in3);
    default:
      assert(false, "unexpected scalar opcode");
      return nullptr;
  }
}

// Re-wires and creates a new ideal graph pallet with following connectivity
//   parent(child(cinput1, cinput2), pinput2)
Node* VectorNode::create_reassociated_node(Node* parent, Node* child, Node* cinput1, Node* cinput2,
                                           Node* pinput2, PhaseGVN* phase) {
  Node* cloned_child = child->clone();
  cloned_child->set_req(1, cinput1);
  cloned_child->set_req(2, cinput2);
  cloned_child = phase->transform(cloned_child);
  Node* cloned_parent = parent->clone();
  cloned_parent->set_req(1, cloned_child);
  cloned_parent->set_req(2, pinput2);
  return cloned_parent;
}

// Try to reassociate associative vector operations using the following ideal transformation,
// this will facilitate strength reducing a vector operation with all replicated inputs to
// a scalar operation.
//
// VectorOp (Replicate INP1) (VectorOp (Replicate INP2) INP3) =>
//    VectorOp (VectorOp (Replicate INP1) (Replicate INP2)) INP3
//
Node* VectorNode::reassociate_vector_operation(PhaseGVN* phase) {
  // Enable re-association for integral vector operations.
  if (!is_integral_type(vect_type()->element_basic_type())) {
    return nullptr;
  }

  // Enable re-association only for associative and commutative vector operations.
  if (!is_associative_and_commutative_vector_operation(Opcode())) {
    return nullptr;
  }

  // Reassociation is beneficial if transformed node with replicate inputs can
  // subsequently be collapsed by push_through_replicate into Replicate(ScalarOp(..)).
  // That folding needs a scalar opcode for this operation/element type.
  // Safety check to ensure we skip useless/redundant reassociations.
  if (scalar_opcode(Opcode(), vect_type()->element_basic_type()) == 0) {
    return nullptr;
  }

  Node* in1 = in(1);
  Node* in2 = in(2);
  if (in2->Opcode() == Op_Replicate && in1->Opcode() == Opcode()) {
    swap(in1, in2);
  }

  if (in1->Opcode() != Op_Replicate || in2->Opcode() != Opcode()) {
    return nullptr;
  }

  // Skip predicated vector operations, mask semantics prevent reassociation.
  if (is_predicated_vector() || in2->as_Vector()->is_predicated_vector()) {
    return nullptr;
  }

  Node* in2_1 = in2->in(1);
  Node* in2_2 = in2->in(2);
  if (in2_1->Opcode() == Op_Replicate) {
    return create_reassociated_node(this, in2, in1, in2_1, in2_2, phase);
  } else if (in2_2->Opcode() == Op_Replicate) {
    return create_reassociated_node(this, in2, in1, in2_2, in2_1, phase);
  }

  return nullptr;
}

// Convert vector operation with all Replicate inputs to scalar operation using following
// ideal transformation.
//
// VectorOp (Replicate INP1, Replicate INP2) =>
//   Replicate (ScalarOp INP1, INP2)
//
Node* VectorNode::push_through_replicate(PhaseGVN* phase) {
  BasicType bt = vect_type()->element_basic_type();
  if (!can_push_through_replicate(bt)) {
    return nullptr;
  }

  assert(req() >= 2 && req() <= 4, "unexpected req() %u for %s", req(), NodeClassNames[Opcode()]);

  Node* sinp1 = nullptr;
  Node* sinp2 = nullptr;
  Node* sinp3 = nullptr;

  assert(in(1)->Opcode() == Op_Replicate, "");
  sinp1 = in(1)->in(1);

  if (req() > 2) {
    assert(in(2)->Opcode() == Op_Replicate, "");
    sinp2 = in(2)->in(1);
  }

  if (req() > 3) {
    assert(in(3)->Opcode() == Op_Replicate, "");
    sinp3 = in(3)->in(1);
  }

  Node* sop = make_scalar(phase->C, Opcode(), bt, in(0), sinp1, sinp2, sinp3);
  if (sop == nullptr) {
    return nullptr;
  }

  sop = phase->transform(sop);

  // For subword types, the scalar operation computes at int width and may
  // produce values outside the subword range. Narrow the result unconditionally
  // before feeding it to Replicate.
  if (is_subword_type(bt)) {
    sop = Compile::narrow_value(bt, sop, Type::get_const_basic_type(bt), phase, true);
  }

  return new ReplicateNode(sop, vect_type());
}

Node* VectorNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  Node* n = ideal_partial_operations(phase, this, vect_type());
  if (n != nullptr) {
    return n;
  }

  bool inputs_have_been_swapped = false;
  // Sort inputs of commutative non-predicated vector operations to help value numbering.
  if (should_swap_inputs_to_help_global_value_numbering()) {
    assert(in(1) != in(2), "it is useless to swap identical inputs");
    swap_edges(1, 2);
    inputs_have_been_swapped = true;
  }

  n = push_through_replicate(phase);
  if (n != nullptr) {
    return n;
  }

  n = reassociate_vector_operation(phase);
  if (n != nullptr) {
    return n;
  }
  if (inputs_have_been_swapped) {
    return this;
  }
  return nullptr;
}

// Traverses a chain of VectorMaskCast and returns the first non VectorMaskCast node.
//
// Due to the unique nature of vector masks, for specific IR patterns,
// VectorMaskCast does not affect the output results. For example:
//   (VectorStoreMask (VectorMaskCast* (VectorLoadMask x))) => (x)
//   x remains to be a bool vector with no changes.
// This function can be used to eliminate the VectorMaskCast in such patterns.
Node* VectorNode::uncast_mask(Node* n) {
  while (n->Opcode() == Op_VectorMaskCast) {
    n = n->in(1);
  }
  return n;
}

// Return initial Pack node. Additional operands added with add_opd() calls.
PackNode* PackNode::make(Node* s, uint vlen, BasicType bt) {
  const TypeVect* vt = TypeVect::make(bt, vlen);
  switch (bt) {
  case T_BOOLEAN:
  case T_BYTE:
    return new PackBNode(s, vt);
  case T_CHAR:
  case T_SHORT:
    return new PackSNode(s, vt);
  case T_INT:
    return new PackINode(s, vt);
  case T_LONG:
    return new PackLNode(s, vt);
  case T_FLOAT:
    return new PackFNode(s, vt);
  case T_DOUBLE:
    return new PackDNode(s, vt);
  default:
    fatal("Type '%s' is not supported for vectors", type2name(bt));
    return nullptr;
  }
}

// Create a binary tree form for Packs. [lo, hi) (half-open) range
PackNode* PackNode::binary_tree_pack(int lo, int hi) {
  int ct = hi - lo;
  assert(is_power_of_2(ct), "power of 2");
  if (ct == 2) {
    PackNode* pk = PackNode::make(in(lo), 2, vect_type()->element_basic_type());
    pk->add_opd(in(lo+1));
    return pk;
  } else {
    int mid = lo + ct/2;
    PackNode* n1 = binary_tree_pack(lo,  mid);
    PackNode* n2 = binary_tree_pack(mid, hi );

    BasicType bt = n1->vect_type()->element_basic_type();
    assert(bt == n2->vect_type()->element_basic_type(), "should be the same");
    switch (bt) {
    case T_BOOLEAN:
    case T_BYTE:
      return new PackSNode(n1, n2, TypeVect::make(T_SHORT, 2));
    case T_CHAR:
    case T_SHORT:
      return new PackINode(n1, n2, TypeVect::make(T_INT, 2));
    case T_INT:
      return new PackLNode(n1, n2, TypeVect::make(T_LONG, 2));
    case T_LONG:
      return new Pack2LNode(n1, n2, TypeVect::make(T_LONG, 2));
    case T_FLOAT:
      return new PackDNode(n1, n2, TypeVect::make(T_DOUBLE, 2));
    case T_DOUBLE:
      return new Pack2DNode(n1, n2, TypeVect::make(T_DOUBLE, 2));
    default:
      fatal("Type '%s' is not supported for vectors", type2name(bt));
      return nullptr;
    }
  }
}

// Return the vector version of a scalar load node.
LoadVectorNode* LoadVectorNode::make(int opc, Node* ctl, Node* mem,
                                     Node* adr, const TypePtr* atyp,
                                     uint vlen, BasicType bt,
                                     ControlDependency control_dependency) {
  const TypeVect* vt = TypeVect::make(bt, vlen);
  return new LoadVectorNode(ctl, mem, adr, atyp, vt, control_dependency);
}

Node* LoadVectorNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  Node* n = ideal_partial_operations(phase, this, vect_type());
  if (n != nullptr) {
    return n;
  }
  return LoadNode::Ideal(phase, can_reshape);
}

// Return the vector version of a scalar store node.
StoreVectorNode* StoreVectorNode::make(int opc, Node* ctl, Node* mem, Node* adr,
                                       const TypePtr* atyp, Node* val, uint vlen) {
  return new StoreVectorNode(ctl, mem, adr, atyp, val);
}

Node* StoreVectorNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  Node* n = ideal_partial_operations(phase, this, vect_type());
  if (n != nullptr) {
    return n;
  }
  return StoreNode::Ideal(phase, can_reshape);
}

Node* LoadVectorMaskedNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  if (!in(3)->is_top() && in(3)->Opcode() == Op_VectorMaskGen) {
    Node* mask_len = in(3)->in(1);
    const TypeLong* ty = phase->type(mask_len)->isa_long();
    if (ty && ty->is_con()) {
      BasicType mask_bt = Matcher::vector_element_basic_type(in(3));
      int load_sz = type2aelembytes(mask_bt) * ty->get_con();
      if (load_sz > MaxVectorSize) {
        // After loop opts, cast nodes are aggressively removed, if the input is then transformed
        // into a constant that is outside the range of the removed cast, we may encounter it here.
        // This should be a dead node then.
        assert(Compile::current()->post_loop_opts_phase(), "Unexpected load size");
        return phase->C->top();
      }

      if (load_sz == MaxVectorSize) {
        Node* ctr = in(MemNode::Control);
        Node* mem = in(MemNode::Memory);
        Node* adr = in(MemNode::Address);
        return phase->transform(new LoadVectorNode(ctr, mem, adr, in_adr_type(), vect_type()));
      }
    }
  }
  return LoadVectorNode::Ideal(phase, can_reshape);
}

Node* StoreVectorMaskedNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  if (!in(4)->is_top() && in(4)->Opcode() == Op_VectorMaskGen) {
    Node* mask_len = in(4)->in(1);
    const TypeLong* ty = phase->type(mask_len)->isa_long();
    if (ty && ty->is_con()) {
      BasicType mask_bt = Matcher::vector_element_basic_type(in(4));
      int load_sz = type2aelembytes(mask_bt) * ty->get_con();
      if (load_sz > MaxVectorSize) {
        // After loop opts, cast nodes are aggressively removed, if the input is then transformed
        // into a constant that is outside the range of the removed cast, we may encounter it here.
        // This should be a dead node then.
        assert(Compile::current()->post_loop_opts_phase(), "Unexpected store size");
        return phase->C->top();
      }

      if (load_sz == MaxVectorSize) {
        Node* ctr = in(MemNode::Control);
        Node* mem = in(MemNode::Memory);
        Node* adr = in(MemNode::Address);
        Node* val = in(MemNode::ValueIn);
        return phase->transform(new StoreVectorNode(ctr, mem, adr, in_adr_type(), val));
      }
    }
  }
  return StoreVectorNode::Ideal(phase, can_reshape);
}

int ExtractNode::opcode(BasicType bt) {
  switch (bt) {
    case T_BOOLEAN: return Op_ExtractUB;
    case T_BYTE:    return Op_ExtractB;
    case T_CHAR:    return Op_ExtractC;
    case T_SHORT:   return Op_ExtractS;
    case T_INT:     return Op_ExtractI;
    case T_LONG:    return Op_ExtractL;
    case T_FLOAT:   return Op_ExtractF;
    case T_DOUBLE:  return Op_ExtractD;
    default:
      assert(false, "wrong type: %s", type2name(bt));
      return 0;
  }
}

// Extract a scalar element of vector by constant position.
Node* ExtractNode::make(Node* v, ConINode* pos, BasicType bt) {
  assert(pos->get_int() >= 0 &&
         pos->get_int() < Matcher::max_vector_size(bt), "pos in range");
  switch (bt) {
  case T_BOOLEAN: return new ExtractUBNode(v, pos);
  case T_BYTE:    return new ExtractBNode(v, pos);
  case T_CHAR:    return new ExtractCNode(v, pos);
  case T_SHORT:   return new ExtractSNode(v, pos);
  case T_INT:     return new ExtractINode(v, pos);
  case T_LONG:    return new ExtractLNode(v, pos);
  case T_FLOAT:   return new ExtractFNode(v, pos);
  case T_DOUBLE:  return new ExtractDNode(v, pos);
  default:
    assert(false, "wrong type: %s", type2name(bt));
    return nullptr;
  }
}

int ReductionNode::opcode(int opc, BasicType bt) {
  int vopc = opc;
  switch (opc) {
    case Op_AddI:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR: return 0;
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          vopc = Op_AddReductionVI;
          break;
        default: ShouldNotReachHere(); return 0;
      }
      break;
    case Op_AddL:
      assert(bt == T_LONG, "must be");
      vopc = Op_AddReductionVL;
      break;
    case Op_AddHF:
      assert(bt == T_SHORT, "must be");
      vopc = Op_AddReductionVHF;
      break;
    case Op_AddF:
      assert(bt == T_FLOAT, "must be");
      vopc = Op_AddReductionVF;
      break;
    case Op_AddD:
      assert(bt == T_DOUBLE, "must be");
      vopc = Op_AddReductionVD;
      break;
    case Op_MulI:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR: return 0;
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          vopc = Op_MulReductionVI;
          break;
        default: ShouldNotReachHere(); return 0;
      }
      break;
    case Op_MulL:
      assert(bt == T_LONG, "must be");
      vopc = Op_MulReductionVL;
      break;
    case Op_MulHF:
      assert(bt == T_SHORT, "must be");
      vopc = Op_MulReductionVHF;
      break;
    case Op_MulF:
      assert(bt == T_FLOAT, "must be");
      vopc = Op_MulReductionVF;
      break;
    case Op_MulD:
      assert(bt == T_DOUBLE, "must be");
      vopc = Op_MulReductionVD;
      break;
    case Op_MinI:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR: return 0;
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          vopc = Op_MinReductionV;
          break;
        default: ShouldNotReachHere(); return 0;
      }
      break;
    case Op_MinL:
      assert(bt == T_LONG, "must be");
      vopc = Op_MinReductionV;
      break;
    case Op_MinF:
      assert(bt == T_FLOAT, "must be");
      vopc = Op_MinReductionV;
      break;
    case Op_MinD:
      assert(bt == T_DOUBLE, "must be");
      vopc = Op_MinReductionV;
      break;
    case Op_MaxI:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR: return 0;
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          vopc = Op_MaxReductionV;
          break;
        default: ShouldNotReachHere(); return 0;
      }
      break;
    case Op_MaxL:
      assert(bt == T_LONG, "must be");
      vopc = Op_MaxReductionV;
      break;
    case Op_MaxF:
      assert(bt == T_FLOAT, "must be");
      vopc = Op_MaxReductionV;
      break;
    case Op_MaxD:
      assert(bt == T_DOUBLE, "must be");
      vopc = Op_MaxReductionV;
      break;
    case Op_UMinV:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR: return 0;
        case T_BYTE:
        case T_SHORT:
        case T_INT:
        case T_LONG:
          vopc = Op_UMinReductionV;
          break;
        default: ShouldNotReachHere(); return 0;
      }
      break;
    case Op_UMaxV:
      switch (bt) {
        case T_BOOLEAN:
        case T_CHAR: return 0;
        case T_BYTE:
        case T_SHORT:
        case T_INT:
        case T_LONG:
          vopc = Op_UMaxReductionV;
          break;
        default: ShouldNotReachHere(); return 0;
      }
      break;
    case Op_AndI:
      switch (bt) {
      case T_BOOLEAN:
      case T_CHAR: return 0;
      case T_BYTE:
      case T_SHORT:
      case T_INT:
        vopc = Op_AndReductionV;
        break;
      default: ShouldNotReachHere(); return 0;
      }
      break;
    case Op_AndL:
      assert(bt == T_LONG, "must be");
      vopc = Op_AndReductionV;
      break;
    case Op_OrI:
      switch(bt) {
      case T_BOOLEAN:
      case T_CHAR: return 0;
      case T_BYTE:
      case T_SHORT:
      case T_INT:
        vopc = Op_OrReductionV;
        break;
      default: ShouldNotReachHere(); return 0;
      }
      break;
    case Op_OrL:
      assert(bt == T_LONG, "must be");
      vopc = Op_OrReductionV;
      break;
    case Op_XorI:
      switch(bt) {
      case T_BOOLEAN:
      case T_CHAR: return 0;
      case T_BYTE:
      case T_SHORT:
      case T_INT:
        vopc = Op_XorReductionV;
        break;
      default: ShouldNotReachHere(); return 0;
      }
      break;
    case Op_XorL:
      assert(bt == T_LONG, "must be");
      vopc = Op_XorReductionV;
      break;
    default:
      break;
  }
  return vopc;
}

// Return the appropriate reduction node.
ReductionNode* ReductionNode::make(int opc, Node* ctrl, Node* n1, Node* n2, BasicType bt,
                                   bool requires_strict_order) {

  int vopc = opcode(opc, bt);

  // This method should not be called for unimplemented vectors.
  guarantee(vopc != opc, "Vector for '%s' is not implemented", NodeClassNames[opc]);

  switch (vopc) {
  case Op_AddReductionVI: return new AddReductionVINode(ctrl, n1, n2);
  case Op_AddReductionVL: return new AddReductionVLNode(ctrl, n1, n2);
  case Op_AddReductionVHF: return new AddReductionVHFNode(ctrl, n1, n2, requires_strict_order);
  case Op_AddReductionVF: return new AddReductionVFNode(ctrl, n1, n2, requires_strict_order);
  case Op_AddReductionVD: return new AddReductionVDNode(ctrl, n1, n2, requires_strict_order);
  case Op_MulReductionVI: return new MulReductionVINode(ctrl, n1, n2);
  case Op_MulReductionVL: return new MulReductionVLNode(ctrl, n1, n2);
  case Op_MulReductionVHF: return new MulReductionVHFNode(ctrl, n1, n2, requires_strict_order);
  case Op_MulReductionVF: return new MulReductionVFNode(ctrl, n1, n2, requires_strict_order);
  case Op_MulReductionVD: return new MulReductionVDNode(ctrl, n1, n2, requires_strict_order);
  case Op_MinReductionV:  return new MinReductionVNode (ctrl, n1, n2);
  case Op_MaxReductionV:  return new MaxReductionVNode (ctrl, n1, n2);
  case Op_UMinReductionV: return new UMinReductionVNode(ctrl, n1, n2);
  case Op_UMaxReductionV: return new UMaxReductionVNode(ctrl, n1, n2);
  case Op_AndReductionV:  return new AndReductionVNode (ctrl, n1, n2);
  case Op_OrReductionV:   return new OrReductionVNode  (ctrl, n1, n2);
  case Op_XorReductionV:  return new XorReductionVNode (ctrl, n1, n2);
  default:
    assert(false, "unknown node: %s", NodeClassNames[vopc]);
    return nullptr;
  }
}

Node* ReductionNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  Node* n = ideal_partial_operations(phase, this, vect_type());
  if (n != nullptr) {
    return n;
  }
  return Node::Ideal(phase, can_reshape);
}

// Convert fromLong to maskAll if the input sets or unsets all lanes.
static Node* convertFromLongToMaskAll(PhaseGVN* phase, const TypeLong* bits_type, const TypeVect* vt) {
  uint vlen = vt->length();
  BasicType bt = vt->element_basic_type();
  // The "maskAll" API uses the corresponding integer types for floating-point data.
  BasicType maskall_bt = (bt == T_FLOAT) ? T_INT : (bt == T_DOUBLE) ? T_LONG : bt;

  if (VectorNode::is_maskall_type(bits_type, vlen) &&
      Matcher::match_rule_supported_vector(Op_Replicate, vlen, maskall_bt)) {
    Node* con = nullptr;
    jlong con_value = bits_type->get_con() == 0L ? 0L : -1L;
    if (maskall_bt == T_LONG) {
      con = phase->longcon(con_value);
    } else {
      con = phase->intcon(con_value);
    }
    Node* res = VectorNode::scalar2vector(con, vlen, maskall_bt, vt->is_pvectmask());
    // Convert back to the original floating-point data type.
    if (is_floating_point_type(bt)) {
      res = new VectorMaskCastNode(phase->transform(res), vt);
    }
    return res;
  }
  return nullptr;
}

Node* VectorLoadMaskNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  // VectorLoadMask(VectorLongToMask(-1/0)) => Replicate(-1/0)
  if (in(1)->Opcode() == Op_VectorLongToMask) {
    const TypeVect* vt = bottom_type()->as_vect();
    Node* res = convertFromLongToMaskAll(phase, in(1)->in(1)->bottom_type()->as_long(), vt);
    if (res != nullptr) {
      return res;
    }
  }

  return VectorNode::Ideal(phase, can_reshape);
}

Node* VectorLoadMaskNode::Identity(PhaseGVN* phase) {
  BasicType out_bt = type()->as_vect()->element_basic_type();
  if (!Matcher::has_predicated_vectors() && out_bt == T_BOOLEAN) {
    return in(1); // redundant conversion
  }

  return this;
}

Node* VectorStoreMaskNode::Identity(PhaseGVN* phase) {
  // Identity transformation on boolean vectors.
  //   VectorStoreMask (VectorMaskCast* VectorLoadMask bv) elem_size ==> bv
  //   vector[n]{bool} => vector[n]{t} => vector[n]{bool}
  Node* in1 = VectorNode::uncast_mask(in(1));
  if (in1->Opcode() == Op_VectorLoadMask) {
    assert(length() == in1->as_Vector()->length(), "vector length must match");
    return in1->in(1);
  }
  return this;
}

VectorStoreMaskNode* VectorStoreMaskNode::make(PhaseGVN& gvn, Node* in, BasicType in_type, uint num_elem) {
  assert(in->bottom_type()->is_vect(), "sanity");
  const TypeVect* vt = TypeVect::make(T_BOOLEAN, num_elem);
  int elem_size = type2aelembytes(in_type);
  return new VectorStoreMaskNode(in, gvn.intcon(elem_size), vt);
}

VectorNode* VectorCastNode::make(int vopc, Node* n1, BasicType bt, uint vlen) {
  const TypeVect* vt = TypeVect::make(bt, vlen);
  return VectorNode::make(vopc, n1, nullptr, vt);
}

int VectorCastNode::opcode(int sopc, BasicType bt, bool is_signed) {
  assert((is_integral_type(bt) && bt != T_LONG) || is_signed, "");

  // Handle special case for to/from Half Float conversions
  switch (sopc) {
    case Op_ConvHF2F:
      if (!is_signed || (bt != T_SHORT)) {
        return 0;
      }
      return Op_VectorCastHF2F;
    case Op_ConvF2HF:
      assert(bt == T_FLOAT, "");
      return Op_VectorCastF2HF;
    default:
      // Handled normally below
      break;
  }

  // Handle normal conversions
  switch (bt) {
    case T_BYTE:   return is_signed ? Op_VectorCastB2X : Op_VectorUCastB2X;
    case T_SHORT:  return is_signed ? Op_VectorCastS2X : Op_VectorUCastS2X;
    case T_INT:    return is_signed ? Op_VectorCastI2X : Op_VectorUCastI2X;
    case T_LONG:   return Op_VectorCastL2X;
    case T_FLOAT:  return Op_VectorCastF2X;
    case T_DOUBLE: return Op_VectorCastD2X;
    default:
      assert(bt == T_CHAR || bt == T_BOOLEAN, "unknown type: %s", type2name(bt));
      return 0;
  }
}

bool VectorCastNode::implemented(int opc, uint vlen, BasicType src_type, BasicType dst_type) {
  if (is_java_primitive(dst_type) &&
      is_java_primitive(src_type) &&
      (vlen > 1) && is_power_of_2(vlen) &&
      // In rare case, the input to the VectorCast could be a Replicate node. We need to make sure creating is supported:
      // check the src_type:
      VectorNode::vector_size_supported_auto_vectorization(src_type, vlen) &&
      VectorNode::vector_size_supported_auto_vectorization(dst_type, vlen)) {
    int vopc = VectorCastNode::opcode(opc, src_type);
    return vopc > 0 && Matcher::match_rule_supported_auto_vectorization(vopc, vlen, dst_type);
  }
  return false;
}

bool VectorCastNode::is_supported_subword_cast(BasicType def_bt, BasicType use_bt, const uint pack_size) {
  assert(def_bt != use_bt, "use and def types must be different");

  // Opcode is only required to disambiguate half float, so we pass -1 as it can't be encountered here.
  return (is_subword_type(def_bt) || is_subword_type(use_bt)) && VectorCastNode::implemented(-1, pack_size, def_bt, use_bt);
}

Node* VectorCastNode::Identity(PhaseGVN* phase) {
  if (!in(1)->is_top()) {
    BasicType  in_bt = in(1)->bottom_type()->as_vect()->element_basic_type();
    BasicType out_bt = vect_type()->element_basic_type();
    if (in_bt == out_bt) {
      return in(1); // redundant cast
    }
  }
  return this;
}

Node* ReductionNode::make_identity_con_scalar(PhaseGVN& gvn, int sopc, BasicType bt) {
  int vopc = opcode(sopc, bt);
  guarantee(vopc != sopc, "Vector reduction for '%s' is not implemented", NodeClassNames[sopc]);

  switch (vopc) {
    case Op_AndReductionV:
      switch (bt) {
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          return gvn.makecon(TypeInt::MINUS_1);
        case T_LONG:
          return gvn.makecon(TypeLong::MINUS_1);
        default:
          fatal("Missed vector creation for '%s' as the basic type is not correct.", NodeClassNames[vopc]);
          return nullptr;
      }
      break;
    case Op_AddReductionVHF:
      return gvn.makecon(TypeH::ZERO);
    case Op_AddReductionVI: // fallthrough
    case Op_AddReductionVL: // fallthrough
    case Op_AddReductionVF: // fallthrough
    case Op_AddReductionVD:
    case Op_OrReductionV:
    case Op_XorReductionV:
      return gvn.zerocon(bt);
    case Op_MulReductionVI:
      return gvn.makecon(TypeInt::ONE);
    case Op_MulReductionVL:
      return gvn.makecon(TypeLong::ONE);
    case Op_MulReductionVHF:
      return gvn.makecon(TypeH::ONE);
    case Op_MulReductionVF:
      return gvn.makecon(TypeF::ONE);
    case Op_MulReductionVD:
      return gvn.makecon(TypeD::ONE);
    case Op_MinReductionV:
      switch (bt) {
        case T_BYTE:
          return gvn.makecon(TypeInt::make(max_jbyte));
        case T_SHORT:
          return gvn.makecon(TypeInt::make(max_jshort));
        case T_INT:
          return gvn.makecon(TypeInt::MAX);
        case T_LONG:
          return gvn.makecon(TypeLong::MAX);
        case T_FLOAT:
          return gvn.makecon(TypeF::POS_INF);
        case T_DOUBLE:
          return gvn.makecon(TypeD::POS_INF);
          default: Unimplemented(); return nullptr;
      }
      break;
    case Op_MaxReductionV:
      switch (bt) {
        case T_BYTE:
          return gvn.makecon(TypeInt::make(min_jbyte));
        case T_SHORT:
          return gvn.makecon(TypeInt::make(min_jshort));
        case T_INT:
          return gvn.makecon(TypeInt::MIN);
        case T_LONG:
          return gvn.makecon(TypeLong::MIN);
        case T_FLOAT:
          return gvn.makecon(TypeF::NEG_INF);
        case T_DOUBLE:
          return gvn.makecon(TypeD::NEG_INF);
          default: Unimplemented(); return nullptr;
      }
      break;
    case Op_UMinReductionV:
      switch (bt) {
        case T_BYTE:
          return gvn.makecon(TypeInt::make(max_jubyte));
        case T_SHORT:
          return gvn.makecon(TypeInt::make(max_jushort));
        case T_INT:
          return gvn.makecon(TypeInt::MINUS_1);
        case T_LONG:
          return gvn.makecon(TypeLong::MINUS_1);
        default: Unimplemented(); return nullptr;
      }
      break;
    case Op_UMaxReductionV:
      switch (bt) {
        case T_BYTE:
        case T_SHORT:
        case T_INT:
          return gvn.makecon(TypeInt::ZERO);
        case T_LONG:
          return gvn.makecon(TypeLong::ZERO);
        default: Unimplemented(); return nullptr;
      }
      break;
    default:
      fatal("Missed vector creation for '%s'", NodeClassNames[vopc]);
      return nullptr;
  }
}

bool ReductionNode::implemented(int opc, uint vlen, BasicType bt) {
  if (is_java_primitive(bt) &&
      (vlen > 1) && is_power_of_2(vlen) &&
      VectorNode::vector_size_supported_auto_vectorization(bt, vlen)) {
    int vopc = ReductionNode::opcode(opc, bt);
    return vopc != opc && Matcher::match_rule_supported_auto_vectorization(vopc, vlen, bt);
  }
  return false;
}

bool ReductionNode::auto_vectorization_requires_strict_order(int vopc) {
  switch (vopc) {
    case Op_AddReductionVI:
    case Op_AddReductionVL:
    case Op_MulReductionVI:
    case Op_MulReductionVL:
    case Op_MinReductionV:
    case Op_MaxReductionV:
    case Op_AndReductionV:
    case Op_OrReductionV:
    case Op_XorReductionV:
      // These are cases that all have associative operations, which can
      // thus be reordered, allowing non-strict order reductions.
      return false;
    case Op_AddReductionVHF:
    case Op_MulReductionVHF:
    case Op_AddReductionVF:
    case Op_MulReductionVF:
    case Op_AddReductionVD:
    case Op_MulReductionVD:
      // Floating-point addition and multiplication are non-associative,
      // so AddReductionVHF/VF/VD and MulReductionVHF/VF/VD require strict ordering
      // in auto-vectorization.
      return true;
    default:
      assert(false, "not handled: %s", NodeClassNames[vopc]);
      return true;
  }
}

MacroLogicVNode* MacroLogicVNode::make(PhaseGVN& gvn, Node* in1, Node* in2, Node* in3,
                                       Node* mask, uint truth_table, const TypeVect* vt) {
  assert(truth_table <= 0xFF, "invalid");
  assert(in1->bottom_type()->as_vect()->length_in_bytes() == vt->length_in_bytes(), "mismatch");
  assert(in2->bottom_type()->as_vect()->length_in_bytes() == vt->length_in_bytes(), "mismatch");
  assert(in3->bottom_type()->as_vect()->length_in_bytes() == vt->length_in_bytes(), "mismatch");
  assert(!mask || mask->bottom_type()->is_pvectmask(), "predicated register type expected");
  Node* fn = gvn.intcon(truth_table);
  return new MacroLogicVNode(in1, in2, in3, fn, mask, vt);
}

Node* VectorNode::degenerate_vector_rotate(Node* src, Node* cnt, bool is_rotate_left,
                                           int vlen, BasicType bt, PhaseGVN* phase, Node* mask) {
  assert(is_integral_type(bt), "sanity");
  const TypeVect* vt = TypeVect::make(bt, vlen);

  int shift_mask = (type2aelembytes(bt) * 8) - 1;
  int shiftLOpc = (bt == T_LONG) ? Op_LShiftL : Op_LShiftI;
  auto urshiftopc = [=]() {
    switch(bt) {
      case T_INT: return Op_URShiftI;
      case T_LONG: return Op_URShiftL;
      case T_BYTE: return Op_URShiftB;
      case T_SHORT: return Op_URShiftS;
      default: return (Opcodes)0;
    }
  };
  int shiftROpc = urshiftopc();

  // Compute shift values for right rotation and
  // later swap them in case of left rotation.
  Node* shiftRCnt = nullptr;
  Node* shiftLCnt = nullptr;
  const TypeInt* cnt_type = cnt->bottom_type()->isa_int();
  bool is_binary_vector_op = false;
  if (cnt_type && cnt_type->is_con()) {
    // Constant shift.
    int shift = cnt_type->get_con() & shift_mask;
    shiftRCnt = phase->intcon(shift);
    shiftLCnt = phase->intcon((shift_mask + 1 - shift) & shift_mask);
  } else if (cnt->Opcode() == Op_Replicate) {
    // Scalar variable shift, handle replicates generated by auto vectorizer.
    cnt = cnt->in(1);
    if (bt == T_LONG) {
      // Shift count vector for Rotate vector has long elements too.
      if (cnt->Opcode() == Op_ConvI2L) {
        cnt = cnt->in(1);
      } else {
        assert(cnt->bottom_type()->is_long(), "long type shift count expected");
        cnt = phase->transform(new ConvL2INode(cnt));
      }
    }
    shiftRCnt = phase->transform(new AndINode(cnt, phase->intcon(shift_mask)));
    shiftLCnt = phase->transform(new SubINode(phase->intcon(shift_mask + 1), shiftRCnt));
    shiftLCnt = phase->transform(new AndINode(shiftLCnt, phase->intcon(shift_mask)));
  } else {
    // Variable vector rotate count.
    assert(Matcher::supports_vector_variable_shifts(), "");

    int subVopc = 0;
    Node* shift_mask_node = nullptr;
    Node* shift_width_node = nullptr;

    assert(cnt->bottom_type()->is_vect(), "Unexpected shift");
    if (bt == T_LONG) {
      shift_mask_node = phase->longcon(shift_mask);
      shift_width_node = phase->longcon(shift_mask + 1);
      subVopc = VectorNode::opcode(Op_SubL, bt);
    } else {
      shift_mask_node = phase->intcon(shift_mask);
      shift_width_node = phase->intcon(shift_mask + 1);
      subVopc = VectorNode::opcode(Op_SubI, bt);
    }
    Node* vector_mask = phase->transform(VectorNode::scalar2vector(shift_mask_node, vlen, bt));
    shiftRCnt = phase->transform(VectorNode::make(Op_AndV, cnt, vector_mask, vt));
    Node* vector_width = phase->transform(VectorNode::scalar2vector(shift_width_node, vlen, bt));
    shiftLCnt = phase->transform(VectorNode::make(subVopc, vector_width, shiftRCnt, vt));
    is_binary_vector_op = true;
  }

  // Swap the computed left and right shift counts.
  if (is_rotate_left) {
    swap(shiftRCnt,shiftLCnt);
  }

  if (!is_binary_vector_op) {
    shiftLCnt = phase->transform(new LShiftCntVNode(shiftLCnt, vt));
    shiftRCnt = phase->transform(new RShiftCntVNode(shiftRCnt, vt));
  }

  VectorNode* lshift = VectorNode::make(shiftLOpc, src, shiftLCnt, vlen, bt, is_binary_vector_op);
  VectorNode* rshift = VectorNode::make(shiftROpc, src, shiftRCnt, vlen, bt, is_binary_vector_op);
  if (mask != nullptr) {
    lshift->add_req(mask);
    lshift->add_flag(Node::Flag_is_predicated_vector);
    rshift->add_req(mask);
    rshift->add_flag(Node::Flag_is_predicated_vector);
  }

  // If the shifts are predicated, inactive lanes in both results keep src.
  // An unpredicated OrV is correct because src | src is src.
  return new OrVNode(phase->transform(lshift), phase->transform(rshift), vt);
}

Node* RotateVNode::get_or_make_vector_rotate_count(Node* count, const TypeVect* vt, PhaseGVN* phase) {
  BasicType bt = vt->element_basic_type();
  const Type* count_type = count->bottom_type();
  const TypeVect* count_vt = count_type->isa_vect();
  if (count_vt != nullptr) {
    return Type::equals(vt, count_vt) ? count : nullptr;
  }

  // Scalar counts are replicated as vector counts.
  if (bt == T_LONG) {
    if (count_type->isa_int() != nullptr) {
      count = phase->transform(new ConvI2LNode(count));
    } else if (count_type->isa_long() == nullptr) {
      return nullptr;
    }
  } else {
    assert(bt == T_BYTE || bt == T_SHORT || bt == T_INT, "rotate count must be byte, short, or int");
    if (count_type->isa_long() != nullptr) {
      count = phase->transform(new ConvL2INode(count));
    } else if (count_type->isa_int() == nullptr) {
      return nullptr;
    }
  }
  if (!Matcher::match_rule_supported_vector(Op_Replicate, vt->length(), bt)) {
    return nullptr;
  }
  return phase->transform(new ReplicateNode(count, vt));
}

bool RotateVNode::rotate_count_is_con(Node* count, jint& value) {
  const TypeInt* int_type = count->bottom_type()->isa_int();
  if (int_type != nullptr) {
    if (!int_type->is_con()) {
      return false;
    }
    value = int_type->get_con();
    return true;
  }

  const TypeLong* long_type = count->bottom_type()->isa_long();
  if (long_type == nullptr || !long_type->is_con()) {
    return false;
  }
  value = (jint)long_type->get_con();
  return true;
}

// Fold consecutive vector rotates:
// RotateLeftV  (RotateLeftV  src cnt1) cnt2  => RotateLeftV  src (cnt1 + cnt2)
// RotateRightV (RotateRightV src cnt1) cnt2  => RotateRightV src (cnt1 + cnt2)
// RotateLeftV  (RotateRightV src cnt1) cnt2  => RotateLeftV  src (cnt2 - cnt1)
// RotateRightV (RotateLeftV  src cnt1) cnt2  => RotateRightV src (cnt2 - cnt1)
Node* RotateVNode::fold_vector_rotates(PhaseGVN* phase) {
  if (is_predicated_vector()) {
    return nullptr;
  }
  Node* src = in(1);
  if (!VectorNode::is_vector_rotate(src->Opcode())) {
    return nullptr;
  }
  VectorNode* src_rotate = src->as_Vector();
  if (src_rotate->is_predicated_vector() ||
      !Type::equals(vect_type(), src_rotate->vect_type())) {
    return nullptr;
  }

  const TypeVect* vt = vect_type();
  const bool is_rotate_left = Opcode() == Op_RotateLeftV;
  const bool src_is_rotate_left = src_rotate->Opcode() == Op_RotateLeftV;
  const bool same_direction = is_rotate_left == src_is_rotate_left;
  Node* rotate_count = in(2);
  Node* src_count = src_rotate->in(2);
  BasicType bt = vt->element_basic_type();

  Node* folded_count = nullptr;
  const TypeVect* src_count_vt = src_count->bottom_type()->isa_vect();
  const TypeVect* rotate_count_vt = rotate_count->bottom_type()->isa_vect();
  if (src_count_vt != nullptr || rotate_count_vt != nullptr) {
    Node* src_count_vector = get_or_make_vector_rotate_count(src_count, vt, phase);
    Node* rotate_count_vector = get_or_make_vector_rotate_count(rotate_count, vt, phase);
    if (src_count_vector == nullptr || rotate_count_vector == nullptr) {
      return nullptr;
    }
    int addvopc = VectorNode::opcode(bt == T_LONG ? Op_AddL : Op_AddI, bt);
    int subvopc = VectorNode::opcode(bt == T_LONG ? Op_SubL : Op_SubI, bt);
    int folded_count_opc = same_direction ? addvopc : subvopc;
    if (!Matcher::match_rule_supported_vector(folded_count_opc, vt->length(), bt)) {
      return nullptr;
    }
    folded_count = phase->transform(VectorNode::make(folded_count_opc, rotate_count_vector, src_count_vector, vt));
  } else {
    jint src_count_value = 0;
    jint rotate_count_value = 0;
    if (!rotate_count_is_con(src_count, src_count_value) ||
        !rotate_count_is_con(rotate_count, rotate_count_value)) {
      return nullptr;
    }

    const jint shift_mask = (type2aelembytes(bt) * BitsPerByte) - 1;
    const jint folded_count_value = same_direction ?
                                    (java_add(src_count_value, rotate_count_value) & shift_mask) :
                                    (java_subtract(rotate_count_value, src_count_value) & shift_mask);
    folded_count = phase->intcon(folded_count_value);
    if (!Matcher::supports_vector_constant_rotates(folded_count_value)) {
      folded_count = get_or_make_vector_rotate_count(folded_count, vt, phase);
      if (folded_count == nullptr) {
        return nullptr;
      }
    }
  }

  if (is_rotate_left) {
    return new RotateLeftVNode(src_rotate->in(1), folded_count, vt);
  }
  return new RotateRightVNode(src_rotate->in(1), folded_count, vt);
}

Node* RotateVNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  const int rotate_opc = Opcode();
  const bool is_rotate_left = rotate_opc == Op_RotateLeftV;
  assert(is_rotate_left || rotate_opc == Op_RotateRightV, "unexpected rotate opcode");

  Node* folded_rotate = fold_vector_rotates(phase);
  if (folded_rotate != nullptr) {
    return folded_rotate;
  }

  if (!phase->C->post_loop_opts_phase()) {
    phase->C->record_for_post_loop_opts_igvn(this);
    return nullptr;
  }

  const int vlen = length();
  const BasicType bt = vect_type()->element_basic_type();
  if (VectorNode::should_degenerate_vector_rotate(this)) {
    Node* mask = is_predicated_vector() ? in(3) : nullptr;
    return VectorNode::degenerate_vector_rotate(in(1), in(2), is_rotate_left, vlen, bt, phase, mask);
  }
  return nullptr;
}

#ifndef PRODUCT
void VectorMaskCmpNode::dump_spec(outputStream *st) const {
  st->print(" %d #", _predicate); _type->dump_on(st);
}
#endif // PRODUCT

Node* VectorReinterpretNode::Identity(PhaseGVN *phase) {
  Node* n = in(1);
  if (n->Opcode() == Op_VectorReinterpret) {
    // "VectorReinterpret (VectorReinterpret node) ==> node" if:
    //   1) Types of 'node' and 'this' are identical
    //   2) Truncations are not introduced by the first VectorReinterpret
    if (Type::equals(bottom_type(), n->in(1)->bottom_type()) &&
        length_in_bytes() <= n->bottom_type()->as_vect()->length_in_bytes()) {
      return n->in(1);
    }
  }
  return this;
}

Node* VectorInsertNode::make(Node* vec, Node* new_val, int position, PhaseGVN& gvn) {
  assert(position < (int)vec->bottom_type()->as_vect()->length(), "pos in range");
  ConINode* pos = gvn.intcon(position);
  return new VectorInsertNode(vec, new_val, pos, vec->bottom_type()->as_vect());
}

Node* VectorUnboxNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  Node* n = obj()->uncast();
  if (EnableVectorReboxing && n->Opcode() == Op_VectorBox) {
    if (Type::equals(bottom_type(), n->in(VectorBoxNode::Value)->bottom_type())) {
      // Handled by VectorUnboxNode::Identity()
    } else {
      VectorBoxNode* vbox = static_cast<VectorBoxNode*>(n);
      ciKlass* vbox_klass = vbox->box_type()->instance_klass();
      const TypeVect* in_vt = vbox->vec_type();
      const TypeVect* out_vt = type()->as_vect();

      if (in_vt->length() == out_vt->length()) {
        Node* value = vbox->in(VectorBoxNode::Value);
        if (phase->type(value) == Type::TOP) {
          return nullptr;
        }

        bool is_vector_mask = vbox_klass->is_subclass_of(ciEnv::current()->vector_VectorMask_klass());
        if (is_vector_mask) {
          // VectorUnbox (VectorBox vmask) ==> VectorMaskCast vmask
          const TypeVect* vmask_type = TypeVect::makemask(out_vt->element_basic_type(), out_vt->length());
          const TypeVect* value_type = value->bottom_type()->as_vect();
          // Very rarely, profiling can give us output types that are not
          // compatible with the input type, where one is PVectMask and
          // the other not. Such a path should be unreachable anyway.
          if (value_type->is_pvectmask() == vmask_type->is_pvectmask()) {
            return new VectorMaskCastNode(value, vmask_type);
          }
        } else {
          // Vector type mismatch is only supported for masks, but sometimes it happens in pathological cases.
        }
      } else {
        // Vector length mismatch.
        // Sometimes happen in pathological cases (e.g., when unboxing happens in effectively dead code).
      }
    }
  }
  return nullptr;
}

Node* VectorUnboxNode::Identity(PhaseGVN* phase) {
  Node* n = obj()->uncast();
  if (EnableVectorReboxing && n->Opcode() == Op_VectorBox) {
    if (Type::equals(bottom_type(), n->in(VectorBoxNode::Value)->bottom_type())) {
      return n->in(VectorBoxNode::Value); // VectorUnbox (VectorBox v) ==> v
    } else {
      // Handled by VectorUnboxNode::Ideal().
    }
  }
  return this;
}

const TypeFunc* VectorBoxNode::vec_box_type(const TypeInstPtr* box_type) {
  const Type** fields = TypeTuple::fields(0);
  const TypeTuple *domain = TypeTuple::make(TypeFunc::Parms, fields);

  fields = TypeTuple::fields(1);
  fields[TypeFunc::Parms+0] = box_type;
  const TypeTuple *range = TypeTuple::make(TypeFunc::Parms+1, fields);

  return TypeFunc::make(domain, range);
}

Node* ShiftVNode::Identity(PhaseGVN* phase) {
  Node* in2 = in(2);
  // Shift by ZERO does nothing
  if (is_vshift_cnt(in2) && phase->find_int_type(in2->in(1)) == TypeInt::ZERO) {
    return in(1);
  }
  return this;
}

Node* VectorMaskGenNode::make(Node* length, BasicType mask_bt) {
  int max_vector = Matcher::max_vector_size(mask_bt);
  return make(length, mask_bt, max_vector);
}

Node* VectorMaskGenNode::make(Node* length, BasicType mask_bt, int mask_len) {
  const TypePVectMask* t_vmask = TypePVectMask::make(mask_bt, mask_len);
  return new VectorMaskGenNode(length, t_vmask);
}

Node* VectorMaskOpNode::make(Node* mask, const Type* ty, int mopc) {
  switch(mopc) {
    case Op_VectorMaskTrueCount:
      return new VectorMaskTrueCountNode(mask, ty);
    case Op_VectorMaskLastTrue:
      return new VectorMaskLastTrueNode(mask, ty);
    case Op_VectorMaskFirstTrue:
      return new VectorMaskFirstTrueNode(mask, ty);
    case Op_VectorMaskToLong:
      return new VectorMaskToLongNode(mask, ty);
    default:
      assert(false, "Unhandled operation");
  }
  return nullptr;
}

Node* VectorMaskOpNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  Node* n = ideal_partial_operations(phase, this, vect_type());
  if (n != nullptr) {
    return n;
  }
  return nullptr;
}

Node* VectorMaskCastNode::Identity(PhaseGVN* phase) {
  // (VectorMaskCast+ x) => (x)
  // If the types of the input and output nodes in a VectorMaskCast chain are
  // exactly the same, the intermediate VectorMaskCast nodes can be eliminated.
  Node* n = VectorNode::uncast_mask(this);
  // A chain can also end up converting between different mask types, in which
  // case it must be kept, so the types have to be compared below.
  //
  // Types are hash-consed, so a pointer comparison is enough. It also tolerates
  // the chain ending at a `Top` node on a dead path.
  if (vect_type() == n->bottom_type()) {
    return n;
  }
  return this;
}

// This function does the following optimization:
//   VectorMaskToLong(MaskAll(l)) => (l & (-1ULL >> (64 - vlen)))
//   VectorMaskToLong(VectorStoreMask(Replicate(l))) => (l & (-1ULL >> (64 - vlen)))
// l is -1 or 0.
Node* VectorMaskToLongNode::Ideal_MaskAll(PhaseGVN* phase) {
  Node* in1 = in(1);
  // VectorMaskToLong follows a VectorStoreMask if it doesn't require the mask
  // saved with a predicate type.
  if (in1->Opcode() == Op_VectorStoreMask) {
    Node* mask = in1->in(1);
    // Skip the optimization if the mask is dead.
    if (phase->type(mask) == Type::TOP) {
      return nullptr;
    }
    // If the ideal graph is transformed correctly, the input mask should be a
    // vector type node. Following optimization can ignore the mismatched type
    // issue. But we still keep the sanity check for the mask type by using
    // "as_vect()" in the assertion below, so that there can be less optimizations
    // evolved before the compiler finally runs into a problem.
    assert(!Matcher::mask_op_prefers_predicate(Opcode(), mask->bottom_type()->as_vect()), "sanity");
    in1 = mask;
  }
  if (VectorNode::is_all_ones_vector(in1)) {
    int vlen = in1->bottom_type()->as_vect()->length();
    return new ConLNode(TypeLong::make(-1ULL >> (64 - vlen)));
  }
  if (VectorNode::is_all_zeros_vector(in1)) {
    return new ConLNode(TypeLong::ZERO);
  }
  return nullptr;
}

Node* VectorMaskToLongNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  Node* res = Ideal_MaskAll(phase);
  if (res != nullptr) {
    return res;
  }
  return VectorMaskOpNode::Ideal(phase, can_reshape);
}

Node* VectorMaskToLongNode::Identity(PhaseGVN* phase) {
  if (in(1)->Opcode() == Op_VectorLongToMask) {
    return in(1)->in(1);
  }
  return this;
}

Node* VectorLongToMaskNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  const TypeVect* dst_type = bottom_type()->as_vect();
  uint vlen = dst_type->length();
  bool is_mask = dst_type->is_pvectmask();

  // Pattern:      (VectorLongToMask (AndL (VectorMaskToLong src) mask))
  // Replace with: (VectorMaskCast src)
  //   The cast is needed if there are different mask types, and can be folded otherwise.
  //   The mask has exactly the vlen first bits on: mask = (2 << vlen - 1)
  if (in(1)->Opcode() == Op_AndL &&
      in(1)->in(1)->Opcode() == Op_VectorMaskToLong &&
      in(1)->in(2)->bottom_type()->is_long() &&
      in(1)->in(2)->bottom_type()->as_long()->is_con() &&
      in(1)->in(2)->bottom_type()->as_long()->get_con() == ((1LL << vlen) - 1)) {
    Node* src = in(1)->in(1)->in(1);
    const TypeVect* src_type = src->bottom_type()->as_vect();
    if (src_type->length() == vlen && src_type->is_pvectmask() == is_mask) {
      return new VectorMaskCastNode(src, dst_type);
    }
  }

  // VectorLongToMask(-1/0) => MaskAll(-1/0)
  const TypeLong* bits_type = in(1)->bottom_type()->isa_long();
  if (bits_type && is_mask) {
    Node* res = convertFromLongToMaskAll(phase, bits_type, dst_type);
    if (res != nullptr) {
      return res;
    }
  }

  return VectorNode::Ideal(phase, can_reshape);
}

Node* FmaVNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  // We canonicalize the node by converting "(-a)*b+c" into "b*(-a)+c"
  // This reduces the number of rules in the matcher, as we only need to check
  // for negations on the second argument, and not the symmetric case where
  // the first argument is negated.
  // We cannot do this if the FmaV is masked, since the inactive lanes have to return
  // the first input (i.e. "-a"). If we were to swap the inputs, the inactive lanes would
  // incorrectly return "b".
  if (!is_predicated_vector() && in(1)->is_NegV() && !in(2)->is_NegV()) {
    swap_edges(1, 2);
    return this;
  }
  return VectorNode::Ideal(phase, can_reshape);
}

// Generate other vector nodes to implement the masked/non-masked vector negation.
Node* NegVNode::degenerate_integral_negate(PhaseGVN* phase, bool is_predicated) {
  const TypeVect* vt = vect_type();
  BasicType bt = vt->element_basic_type();
  uint vlen = length();

  // Transformation for predicated NegVI/L
  if (is_predicated) {
      // (NegVI/L src m) ==> (AddVI/L (XorV src (ReplicateI/L -1) m) (ReplicateI/L 1) m)
      Node* const_minus_one = nullptr;
      Node* const_one = nullptr;
      int add_opc;
      if (bt == T_LONG) {
        const_minus_one = phase->longcon(-1L);
        const_one = phase->longcon(1L);
        add_opc = Op_AddL;
      } else {
        const_minus_one = phase->intcon(-1);
        const_one = phase->intcon(1);
        add_opc = Op_AddI;
      }
      const_minus_one = phase->transform(VectorNode::scalar2vector(const_minus_one, vlen, bt));
      Node* xorv = VectorNode::make(Op_XorV, in(1), const_minus_one, vt);
      xorv->add_req(in(2));
      xorv->add_flag(Node::Flag_is_predicated_vector);
      phase->transform(xorv);
      const_one = phase->transform(VectorNode::scalar2vector(const_one, vlen, bt));
      Node* addv = VectorNode::make(VectorNode::opcode(add_opc, bt), xorv, const_one, vt);
      addv->add_req(in(2));
      addv->add_flag(Node::Flag_is_predicated_vector);
      return addv;
  }

  // NegVI/L ==> (SubVI/L (ReplicateI/L 0) src)
  Node* const_zero = nullptr;
  int sub_opc;
  if (bt == T_LONG) {
    const_zero = phase->longcon(0L);
    sub_opc = Op_SubL;
  } else {
    const_zero = phase->intcon(0);
    sub_opc = Op_SubI;
  }
  const_zero = phase->transform(VectorNode::scalar2vector(const_zero, vlen, bt));
  return VectorNode::make(VectorNode::opcode(sub_opc, bt), const_zero, in(1), vt);
}

Node* NegVNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  BasicType bt = vect_type()->element_basic_type();
  uint vlen = length();
  int opc = Opcode();
  if (is_vector_integral_negate(opc)) {
    if (is_predicated_vector()) {
      if (!Matcher::match_rule_supported_vector_masked(opc, vlen, bt)) {
        return degenerate_integral_negate(phase, true);
      }
    } else if (!Matcher::match_rule_supported_vector(opc, vlen, bt)) {
      return degenerate_integral_negate(phase, false);
    }
  }
  return nullptr;
}

static Node* reverse_operations_identity(Node* n, Node* in1) {
  if (n->is_predicated_using_blend()) {
    return n;
  }
  if (n->Opcode() == in1->Opcode()) {
    // OperationV (OperationV X MASK) MASK =>  X
    if (n->is_predicated_vector() && in1->is_predicated_vector() && n->in(2) == in1->in(2)) {
      return in1->in(1);
    // OperationV (OperationV X) =>  X
    } else if (!n->is_predicated_vector() && !in1->is_predicated_vector())  {
      return in1->in(1);
    }
  }
  return n;
}

Node* ReverseBytesVNode::Identity(PhaseGVN* phase) {
  // "(ReverseBytesV X) => X" if the element type is T_BYTE.
  if (vect_type()->element_basic_type() == T_BYTE) {
    return in(1);
  }
  return reverse_operations_identity(this, in(1));
}

Node* ReverseVNode::Identity(PhaseGVN* phase) {
  return reverse_operations_identity(this, in(1));
}

// Optimize away redundant AndV/OrV nodes when the operation
// is applied on the same input node multiple times
static Node* redundant_logical_identity(Node* n) {
  Node* n1 = n->in(1);
  // (OperationV (OperationV src1 src2) src1) => (OperationV src1 src2)
  // (OperationV (OperationV src1 src2) src2) => (OperationV src1 src2)
  // (OperationV (OperationV src1 src2 m1) src1 m1) => (OperationV src1 src2 m1)
  // (OperationV (OperationV src1 src2 m1) src2 m1) => (OperationV src1 src2 m1)
  if (n->Opcode() == n1->Opcode()) {
    if (((!n->is_predicated_vector() && !n1->is_predicated_vector()) ||
         ( n->is_predicated_vector() &&  n1->is_predicated_vector() && n->in(3) == n1->in(3))) &&
         ( n->in(2) == n1->in(1) || n->in(2) == n1->in(2))) {
      return n1;
    }
  }

  Node* n2 = n->in(2);
  if (n->Opcode() == n2->Opcode()) {
    // (OperationV src1 (OperationV src1 src2)) => OperationV(src1, src2)
    // (OperationV src2 (OperationV src1 src2)) => OperationV(src1, src2)
    // (OperationV src1 (OperationV src1 src2 m1) m1) => OperationV(src1 src2 m1)
    // It is not possible to optimize - (OperationV src2 (OperationV src1 src2 m1) m1) as the
    // results of both "OperationV" nodes are different for unmasked lanes
    if ((!n->is_predicated_vector() && !n2->is_predicated_vector() &&
         (n->in(1) == n2->in(1) || n->in(1) == n2->in(2))) ||
         (n->is_predicated_vector() && n2->is_predicated_vector() && n->in(3) == n2->in(3) &&
         n->in(1) == n2->in(1))) {
      return n2;
    }
  }

  return n;
}

Node* AndVNode::Identity(PhaseGVN* phase) {
  // (AndV src (Replicate m1))   => src
  // (AndVMask src (MaskAll m1)) => src
  if (VectorNode::is_all_ones_vector(in(2))) {
    return in(1);
  }
  // (AndV (Replicate zero) src)   => (Replicate zero)
  // (AndVMask (MaskAll zero) src) => (MaskAll zero)
  if (VectorNode::is_all_zeros_vector(in(1))) {
    return in(1);
  }
  // The following transformations are only applied to
  // the un-predicated operation, since the VectorAPI
  // masked operation requires the unmasked lanes to
  // save the same values in the first operand.
  if (!is_predicated_vector()) {
    // (AndV (Replicate m1) src)   => src
    // (AndVMask (MaskAll m1) src) => src
    if (VectorNode::is_all_ones_vector(in(1))) {
      return in(2);
    }
    // (AndV src (Replicate zero))   => (Replicate zero)
    // (AndVMask src (MaskAll zero)) => (MaskAll zero)
    if (VectorNode::is_all_zeros_vector(in(2))) {
      return in(2);
    }
  }

  // (AndV src src)     => src
  // (AndVMask src src) => src
  if (in(1) == in(2)) {
    return in(1);
  }
  return redundant_logical_identity(this);
}

Node* OrVNode::Identity(PhaseGVN* phase) {
  // (OrV (Replicate m1) src)   => (Replicate m1)
  // (OrVMask (MaskAll m1) src) => (MaskAll m1)
  if (VectorNode::is_all_ones_vector(in(1))) {
    return in(1);
  }
  // (OrV src (Replicate zero))   => src
  // (OrVMask src (MaskAll zero)) => src
  if (VectorNode::is_all_zeros_vector(in(2))) {
    return in(1);
  }
  // The following transformations are only applied to
  // the un-predicated operation, since the VectorAPI
  // masked operation requires the unmasked lanes to
  // save the same values in the first operand.
  if (!is_predicated_vector()) {
    // (OrV src (Replicate m1))   => (Replicate m1)
    // (OrVMask src (MaskAll m1)) => (MaskAll m1)
    if (VectorNode::is_all_ones_vector(in(2))) {
      return in(2);
    }
    // (OrV (Replicate zero) src)   => src
    // (OrVMask (MaskAll zero) src) => src
    if (VectorNode::is_all_zeros_vector(in(1))) {
      return in(2);
    }
  }

  // (OrV src src)     => src
  // (OrVMask src src) => src
  if (in(1) == in(2)) {
    return in(1);
  }
  return redundant_logical_identity(this);
}

// Returns whether (XorV (VectorMaskCmp) -1) can be optimized by negating the
// comparison operation.
bool VectorMaskCmpNode::predicate_can_be_negated() {
  switch (_predicate) {
    case BoolTest::eq:
    case BoolTest::ne:
      // eq and ne also apply to floating-point special values like NaN and infinities.
      return true;
    case BoolTest::le:
    case BoolTest::ge:
    case BoolTest::lt:
    case BoolTest::gt:
    case BoolTest::ule:
    case BoolTest::uge:
    case BoolTest::ult:
    case BoolTest::ugt: {
      BasicType bt = vect_type()->element_basic_type();
      // For float and double, we don't know if either comparison operand is a
      // NaN, NaN {le|ge|lt|gt} anything is false, resulting in inconsistent
      // results before and after negation.
      return is_integral_type(bt);
    }
    default:
      return false;
  }
}

// This function transforms the following patterns:
//
// For integer types:
// (XorV (VectorMaskCmp src1 src2 cond) (Replicate -1))
//    => (VectorMaskCmp src1 src2 ncond)
// (XorVMask (VectorMaskCmp src1 src2 cond) (MaskAll m1))
//    => (VectorMaskCmp src1 src2 ncond)
// (XorV (VectorMaskCast (VectorMaskCmp src1 src2 cond)) (Replicate -1))
//    => (VectorMaskCast (VectorMaskCmp src1 src2 ncond))
// (XorVMask (VectorMaskCast (VectorMaskCmp src1 src2 cond)) (MaskAll m1))
//    => (VectorMaskCast (VectorMaskCmp src1 src2 ncond))
// cond can be eq, ne, le, ge, lt, gt, ule, uge, ult and ugt.
// ncond is the negative comparison of cond.
//
// For float and double types:
// (XorV (VectorMaskCast (VectorMaskCmp src1 src2 cond)) (Replicate -1))
//    => (VectorMaskCast (VectorMaskCmp src1 src2 ncond))
// (XorVMask (VectorMaskCast (VectorMaskCmp src1 src2 cond)) (MaskAll m1))
//    => (VectorMaskCast (VectorMaskCmp src1 src2 ncond))
// cond can be eq or ne.
Node* XorVNode::Ideal_XorV_VectorMaskCmp(PhaseGVN* phase, bool can_reshape) {
  Node* in1 = in(1);
  Node* in2 = in(2);
  // Transformations for predicated vectors are not supported for now.
  if (is_predicated_vector()) {
    return nullptr;
  }

  // XorV/XorVMask is commutative, swap VectorMaskCmp/VectorMaskCast to in1.
  if (VectorNode::is_all_ones_vector(in1)) {
    swap(in1, in2);
  }

  bool with_vector_mask_cast = false;
  // Required conditions:
  //   1. VectorMaskCast and VectorMaskCmp should only have a single use,
  //      otherwise the optimization may be unprofitable.
  //   2. The predicate of VectorMaskCmp should be negatable.
  //   3. The second input should be an all true vector mask.
  if (in1->Opcode() == Op_VectorMaskCast) {
    if (in1->outcnt() != 1) {
      return nullptr;
    }
    with_vector_mask_cast = true;
    in1 = in1->in(1);
  }
  if (in1->Opcode() != Op_VectorMaskCmp ||
      in1->outcnt() != 1 ||
      in1->is_predicated_vector() ||
      !in1->as_VectorMaskCmp()->predicate_can_be_negated() ||
      !VectorNode::is_all_ones_vector(in2)) {
    return nullptr;
  }

  BoolTest::mask neg_cond = BoolTest::negate_mask((in1->as_VectorMaskCmp())->get_predicate());
  ConINode* predicate_node = phase->intcon(neg_cond);
  const TypeVect* vt = in1->as_Vector()->vect_type();
  Node* res = new VectorMaskCmpNode(neg_cond, in1->in(1), in1->in(2), predicate_node, vt);
  if (with_vector_mask_cast) {
    // We optimized out a VectorMaskCast, regenerate one to ensure type correctness.
    res = new VectorMaskCastNode(phase->transform(res), vect_type());
  }
  return res;
}

// XorV(a, AndV(sel, XorV(a, b)))       => VectorBitwiseBlend(a, b, sel)
// XorV(a, AndV(sel, XorV(a, b)), mask) =>
//   VectorBlend(a, VectorBitwiseBlend(a, b, sel), mask)
Node* XorVNode::Ideal_XorV_to_VectorBitwiseBlend(PhaseGVN* phase, bool can_reshape) {
  const TypeVect* vt = vect_type();
  BasicType bt = vt->element_basic_type();
  uint vlen = vt->length();
  if (!Matcher::match_rule_supported_vector(Op_VectorBitwiseBlend, vlen, bt)) {
    return nullptr;
  }

  bool is_masked = is_predicated_vector();
  if (is_masked &&
      !Matcher::match_rule_supported_vector(Op_VectorBlend, vlen, bt)) {
    return nullptr;
  }

  // For the predicated case in(1) is fixed as the merge source. Otherwise the
  // outer XorV is commutative.
  Node* a = nullptr;
  Node* andv = nullptr;
  if (is_masked || in(2)->Opcode() == Op_AndV) {
    andv = in(2);
    a = in(1);
  } else {
    andv = in(1);
    a = in(2);
  }
  if (andv->Opcode() != Op_AndV || andv->is_predicated_vector()) {
    return nullptr;
  }

  Node* sel = nullptr;
  Node* inner_xor = nullptr;
  if (andv->in(2)->Opcode() == Op_XorV) {
    inner_xor = andv->in(2);
    sel = andv->in(1);
  } else if (andv->in(1)->Opcode() == Op_XorV) {
    inner_xor = andv->in(1);
    sel = andv->in(2);
  } else {
    return nullptr;
  }
  if (inner_xor->is_predicated_vector()) {
    return nullptr;
  }

  Node* b = nullptr;
  if (inner_xor->in(1) == a) {
    b = inner_xor->in(2);
  } else if (inner_xor->in(2) == a) {
    b = inner_xor->in(1);
  } else {
    return nullptr;
  }

  // Dead code can leave TOP on the inputs. TOP is a unique node, so the
  // identity checks above match it spuriously, and VectorBitwiseBlendNode
  // requires all of its inputs to be vectors.
  if (a->is_top() || b->is_top() || sel->is_top()) {
    return nullptr;
  }

  Node* blend = new VectorBitwiseBlendNode(a, b, sel, vt);
  if (!is_masked) {
    return blend;
  }
  blend = phase->transform(blend);
  return new VectorBlendNode(a, blend, in(3));
}

Node* XorVNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  // (XorV src src)      => (Replicate zero)
  // (XorVMask src src)  => (MaskAll zero)
  //
  // The transformation is only applied to the un-predicated
  // operation, since the VectorAPI masked operation requires
  // the unmasked lanes to save the same values in the first
  // operand.
  if (!is_predicated_vector() && (in(1) == in(2))) {
    BasicType bt = vect_type()->element_basic_type();
    Node* zero = phase->transform(phase->zerocon(bt));
    return VectorNode::scalar2vector(zero, length(), bt, bottom_type()->is_pvectmask());
  }

  Node* res = Ideal_XorV_VectorMaskCmp(phase, can_reshape);
  if (res != nullptr) {
    return res;
  }

  res = Ideal_XorV_to_VectorBitwiseBlend(phase, can_reshape);
  if (res != nullptr) {
    return res;
  }
  return VectorNode::Ideal(phase, can_reshape);
}

Node* VectorBlendNode::Identity(PhaseGVN* phase) {
  // (VectorBlend X X MASK) => X
  if (in(1) == in(2)) {
    return in(1);
  }
  return this;
}
static bool is_replicate_uint_constant(const Node* n) {
  return n->Opcode() == Op_Replicate &&
         n->in(1)->is_Con() &&
         n->in(1)->bottom_type()->is_long() &&
         (julong)n->in(1)->bottom_type()->as_long()->get_con() <= 0xFFFFFFFFUL;
}

static bool has_vector_elements_fit_uint(Node* n) {
  auto is_lower_doubleword_mask_pattern = [](const Node* n) {
    return n->Opcode() == Op_AndV &&
           !n->is_predicated_vector() &&
           (is_replicate_uint_constant(n->in(1)) ||
            is_replicate_uint_constant(n->in(2)));
  };

  auto is_clear_upper_doubleword_uright_shift_pattern = [](const Node* n) {
    return n->Opcode() == Op_URShiftVL &&
           !n->is_predicated_vector() &&
           n->in(2)->Opcode() == Op_RShiftCntV && n->in(2)->in(1)->is_Con() &&
           n->in(2)->in(1)->bottom_type()->is_int() &&
           n->in(2)->in(1)->bottom_type()->as_int()->get_con() >= 32;
  };
  return is_lower_doubleword_mask_pattern(n) ||             // (AndV     SRC (Replicate C)) where C <= 0xFFFFFFFF
         is_clear_upper_doubleword_uright_shift_pattern(n); // (URShiftV SRC S) where S >= 32
}

static bool has_vector_elements_fit_int(Node* n) {
  auto is_cast_integer_to_long_pattern = [](const Node* n) {
    return n->Opcode() == Op_VectorCastI2X && Matcher::vector_element_basic_type(n) == T_LONG;
  };

  auto is_clear_upper_doubleword_right_shift_pattern = [](const Node* n) {
    return n->Opcode() == Op_RShiftVL &&
           !n->is_predicated_vector() &&
           n->in(2)->Opcode() == Op_RShiftCntV && n->in(2)->in(1)->is_Con() &&
           n->in(2)->in(1)->bottom_type()->is_int() &&
           n->in(2)->in(1)->bottom_type()->as_int()->get_con() >= 32;
  };

  return is_cast_integer_to_long_pattern(n) ||             // (VectorCastI2X SRC)
         is_clear_upper_doubleword_right_shift_pattern(n); // (RShiftV SRC S) where S >= 32
}

bool MulVLNode::has_int_inputs() const {
  return has_vector_elements_fit_int(in(1)) &&
         has_vector_elements_fit_int(in(2));
}

bool MulVLNode::has_uint_inputs() const {
  return has_vector_elements_fit_uint(in(1)) &&
         has_vector_elements_fit_uint(in(2));
}

static Node* MinMaxV_Common_Ideal(MinMaxVNode* n, PhaseGVN* phase, bool can_reshape) {
  int vopc = n->Opcode();
  int min_opcode = n->min_opcode();
  int max_opcode = n->max_opcode();

  Node* min_op = nullptr;
  Node* max_op = nullptr;
  int lopc = n->in(1)->Opcode();
  int ropc = n->in(2)->Opcode();

  if (lopc == min_opcode && ropc == max_opcode) {
    min_op = n->in(1);
    max_op = n->in(2);
  } else if (lopc == max_opcode && ropc == min_opcode) {
    min_op = n->in(2);
    max_op = n->in(1);
  } else {
    return nullptr;
  }

  // Min (Min(a, b), Max(a, b))  => Min(a, b)
  // Min (Max(a, b), Min(b, a))  => Min(a, b)
  // Max (Min(a, b), Max(a, b))  => Max(a, b)
  // Max (Max(a, b), Min(b, a))  => Max(a, b)

  if (min_op != nullptr && max_op != nullptr) {
    // Skip if predication status is inconsistent across n, min_op, and max_op,
    // or if predicated operands carry different masks.
    if (n->is_predicated_vector() != min_op->is_predicated_vector() ||
        min_op->is_predicated_vector() != max_op->is_predicated_vector()) {
      return nullptr;
    }
    if (min_op->is_predicated_vector() &&
        !(n->in(3) == min_op->in(3) && min_op->in(3) == max_op->in(3))) {
      return nullptr;
    }

    if ((min_op->in(1) == max_op->in(1) && min_op->in(2) == max_op->in(2)) ||
        (min_op->in(2) == max_op->in(1) && min_op->in(1) == max_op->in(2))) {
      // Use n->in(1) inputs for the result to preserve correct merge-masking
      // passthrough: inactive lanes use in(1), so result->in(1) must equal
      // n->in(1)->in(1) to maintain the original passthrough semantics.
      VectorNode* result = VectorNode::make(vopc, n->in(1)->in(1), n->in(1)->in(2), n->bottom_type()->as_vect());
      if (n->is_predicated_vector()) {
        result->add_req(n->in(3));
        result->add_flag(Node::Flag_is_predicated_vector);
      }
      return result;
    }
  }

  return nullptr;
}

Node* MinMaxVNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  Node* progress = MinMaxV_Common_Ideal(this, phase, can_reshape);
  if (progress != nullptr) return progress;

  return VectorNode::Ideal(phase, can_reshape);
}

Node* MinMaxVNode::Identity(PhaseGVN* phase) {
  if (in(1) == in(2)) {
    return in(1);
  }
  return this;
}

Node* VectorSliceNode::Identity(PhaseGVN* phase) {
  jint index = origin()->get_int();
  uint vlen = vect_type()->length_in_bytes();
  if (vlen == (uint) index) {
    return vec2();
  }
  if (index == 0) {
    return vec1();
  }
  return this;
}

Node* VectorSliceNode::Ideal(PhaseGVN* phase, bool can_reshape) {
  const TypeVect* vt = vect_type();
  BasicType elem_bt = vt->element_basic_type();
  uint num_elem = vt->length();
  jint byte_origin = origin()->get_int();

  if (Matcher::vector_slice_prefers_select_from_two_vector(elem_bt, byte_origin)) {
    int add_vopc = VectorNode::opcode(Op_AddI, elem_bt);
    if (Matcher::match_rule_supported_vector(Op_SelectFromTwoVector, num_elem, elem_bt) &&
        Matcher::match_rule_supported_vector(Op_VectorLoadConst, num_elem, elem_bt)     &&
        Matcher::match_rule_supported_vector(Op_Replicate, num_elem, elem_bt)           &&
        Matcher::match_rule_supported_vector(add_vopc, num_elem, elem_bt)) {
      jint elem_origin = byte_origin / type2aelembytes(elem_bt);
      Node* iota  = phase->transform(new VectorLoadConstNode(phase->makecon(TypeInt::ZERO), vt));
      Node* shift = phase->transform(VectorNode::scalar2vector(phase->intcon(elem_origin), num_elem, elem_bt));
      Node* index = phase->transform(VectorNode::make(add_vopc, iota, shift, vt));
      return new SelectFromTwoVectorNode(index, vec1(), vec2(), vt);
    }
  }

  return VectorNode::Ideal(phase, can_reshape);
}

#ifndef PRODUCT
void VectorBoxAllocateNode::dump_spec(outputStream *st) const {
  CallStaticJavaNode::dump_spec(st);
}

#endif // !PRODUCT
