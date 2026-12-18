/*
 * Copyright (c) 2020, 2025, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2020, 2021, Arm Limited. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.  Oracle designates this
 * particular file as subject to the "Classpath" exception as provided
 * by Oracle in the LICENSE file that accompanied this code.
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

package jdk.internal.foreign.abi.aarch64;

import java.lang.foreign.GroupLayout;
import java.lang.foreign.MemoryLayout;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.PaddingLayout;
import java.lang.foreign.SequenceLayout;
import java.lang.foreign.StructLayout;
import java.lang.foreign.UnionLayout;
import java.lang.foreign.ValueLayout;
import java.util.Optional;

public enum TypeClass {
    STRUCT_REGISTER,
    STRUCT_REFERENCE,
    STRUCT_HFA,
    POINTER,
    INTEGER,
    FLOAT;

    private static final int MAX_AGGREGATE_REGS_SIZE = 2;

    private static TypeClass classifyValueType(ValueLayout type) {
        Class<?> carrier = type.carrier();
        if (carrier == boolean.class || carrier == byte.class || carrier == char.class ||
                carrier == short.class || carrier == int.class || carrier == long.class) {
            return INTEGER;
        } else if (carrier == float.class || carrier == double.class) {
            return FLOAT;
        } else if (carrier == MemorySegment.class) {
            return POINTER;
        } else {
            throw new IllegalStateException("Cannot get here: " + carrier.getName());
        }
    }

    static boolean isRegisterAggregate(MemoryLayout type) {
        return type.byteSize() <= MAX_AGGREGATE_REGS_SIZE * 8;
    }

    private static final int MAX_HFA_SCALARS = 4;

    public record HFAScalarLayout(ValueLayout layout, long count) {
        static final HFAScalarLayout EMPTY = new HFAScalarLayout(null, 0);

        public HFAScalarLayout {
            assert count <= MAX_HFA_SCALARS;
            assert layout == null || classifyValueType(layout) == FLOAT;
        }

        boolean compatibleWith(HFAScalarLayout other) {
            return isEmpty() || other.isEmpty()
                || (layout.byteSize() == other.layout.byteSize()
                    && layout.byteAlignment() == other.layout.byteAlignment());
        }

        boolean isEmpty() {
            return count == 0;
        }
    }

    // groups are classified as HFAs when:
    // - their 'flattened' layout has in total > 0 and <= MAX_HFA_SCALARS floats or doubles.
    // - a mix of floats and double is not allowed.
    // - padding is not allowed.
    // - top-level zero-byte groups are not allowed, but nested is fine.
    // - zero-length sequences are not allowed, except when nested in zero-byte groups.
    // - alignment constraint mismatches between the floats/doubles are not allowed,
    //   but we reject non-natural alignment in AbstractLinker already.
    public static Optional<HFAScalarLayout> hfaScalarLayout(GroupLayout layout) {
        return hfaScalarLayoutInternal(layout).filter(layouts -> !layouts.isEmpty());
    }

    private static Optional<HFAScalarLayout> hfaScalarLayoutInternal(MemoryLayout layout) {
        return switch (layout) {
            // empty structs and unions are skipped entirely
            case GroupLayout gl when gl.byteSize() == 0 -> Optional.of(HFAScalarLayout.EMPTY);
            case StructLayout sl -> {
                HFAScalarLayout merged = HFAScalarLayout.EMPTY;
                for (MemoryLayout member : sl.memberLayouts()) {
                    Optional<HFAScalarLayout> memberLayoutsOpt = hfaScalarLayoutInternal(member);
                    if (memberLayoutsOpt.isEmpty()) {
                        yield Optional.empty();
                    }
                    HFAScalarLayout memberLayouts = memberLayoutsOpt.get();

                    // member is HFA compatible, merge
                    if (!merged.compatibleWith(memberLayouts)) {
                        yield Optional.empty();
                    }
                    long newCount = merged.count() + memberLayouts.count();
                    if (newCount > MAX_HFA_SCALARS) {
                        yield Optional.empty();
                    }
                    ValueLayout newLayout = merged.layout() == null ? memberLayouts.layout() : merged.layout();
                    merged = new HFAScalarLayout(newLayout, newCount);
                }
                yield Optional.of(merged);
            }
            case UnionLayout ul -> {
                HFAScalarLayout merged = HFAScalarLayout.EMPTY;
                for (MemoryLayout member : ul.memberLayouts()) {
                    Optional<HFAScalarLayout> memberLayoutsOpt = hfaScalarLayoutInternal(member);
                    if (memberLayoutsOpt.isEmpty()) {
                        yield Optional.empty();
                    }
                    HFAScalarLayout memberLayouts = memberLayoutsOpt.get();

                    // member is HFA compatible, merge
                    if (!merged.compatibleWith(memberLayouts)) {
                        yield Optional.empty();
                    }
                    if (memberLayouts.count() > merged.count()) {
                        merged = memberLayouts;
                    }
                }
                yield Optional.of(merged);
            }
            case SequenceLayout sl -> {
                if (sl.elementCount() == 0) {
                    // a non-empty aggregate (see first case) may not have a zero-length sequence
                    yield Optional.empty();
                }
                Optional<HFAScalarLayout> elementLayoutsOpt = hfaScalarLayoutInternal(sl.elementLayout());
                if (elementLayoutsOpt.isEmpty()) {
                    yield Optional.empty();
                }
                HFAScalarLayout elementLayouts = elementLayoutsOpt.get();

                // element is HFA compatible, merge
                long newCount = elementLayouts.count() * sl.elementCount();
                if (newCount > MAX_HFA_SCALARS) {
                    yield Optional.empty();
                }
                yield Optional.of(new HFAScalarLayout(elementLayouts.layout(), newCount));
            }
            case ValueLayout vl -> {
                TypeClass argClass = classifyValueType(vl);
                if (argClass != FLOAT) {
                    yield Optional.empty();
                }
                yield Optional.of(new HFAScalarLayout(vl, 1));
            }
            case PaddingLayout _ -> Optional.empty();
        };
    }

    private static boolean isHomogeneousFloatAggregate(MemoryLayout type) {
        return type instanceof GroupLayout gl && hfaScalarLayout(gl).isPresent();
    }

    private static TypeClass classifyStructType(MemoryLayout layout) {
        if (isHomogeneousFloatAggregate(layout)) {
            return TypeClass.STRUCT_HFA;
        } else if (isRegisterAggregate(layout)) {
            return TypeClass.STRUCT_REGISTER;
        }
        return TypeClass.STRUCT_REFERENCE;
    }

    public static TypeClass classifyLayout(MemoryLayout type) {
        if (type instanceof ValueLayout) {
            return classifyValueType((ValueLayout) type);
        } else if (type instanceof GroupLayout) {
            return classifyStructType(type);
        } else {
            throw new IllegalArgumentException("Unsupported layout: " + type);
        }
    }
}
