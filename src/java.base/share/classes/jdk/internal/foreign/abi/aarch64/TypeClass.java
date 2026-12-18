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

import java.io.Serial;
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

    public record HFAScalarLayout(ValueLayout layout, long count) {
        static final HFAScalarLayout EMPTY = new HFAScalarLayout(null, 0);

        public HFAScalarLayout {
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

    private static class NotAnHFAError extends RuntimeException {
        static final NotAnHFAError INSTANCE = new NotAnHFAError();

        @Serial
        private static final long serialVersionUID = 0L;
    }

    // groups are classified as HFAs when:
    // - their 'flattened' layout has in total > 0 and <= 4 floats or doubles.
    // - a mix of floats and double is not allowed.
    // - padding is not allowed.
    // - top-level zero-byte groups are not allowed, but nested is fine.
    // - zero-length sequences are not allowed, except when nested in zero-byte groups.
    // - alignment constraint mismatches between the floats/doubles are not allowed,
    //   but we reject non-natural alignment in AbstractLinker already.
    public static Optional<HFAScalarLayout> hfaScalarLayout(GroupLayout layout) {
        try {
            HFAScalarLayout result = hfaScalarLayoutInternal(layout);
            return result.count() > 0 && result.count() <= 4
                ? Optional.of(result)
                : Optional.empty();
        } catch (NotAnHFAError _) {
            return Optional.empty();
        }
    }

    private static HFAScalarLayout hfaScalarLayoutInternal(MemoryLayout layout) throws NotAnHFAError {
        return switch (layout) {
            // empty structs and unions are skipped entirely
            case GroupLayout gl when gl.byteSize() == 0 -> HFAScalarLayout.EMPTY;
            case StructLayout sl -> {
                HFAScalarLayout merged = HFAScalarLayout.EMPTY;
                for (MemoryLayout member : sl.memberLayouts()) {
                    HFAScalarLayout memberLayout = hfaScalarLayoutInternal(member);
                    if (!merged.compatibleWith(memberLayout)) {
                        throw NotAnHFAError.INSTANCE;
                    }
                    long newCount = merged.count() + memberLayout.count();
                    ValueLayout newLayout = merged.isEmpty() ? memberLayout.layout() : merged.layout();
                    merged = new HFAScalarLayout(newLayout, newCount);
                }
                yield merged;
            }
            case UnionLayout ul -> {
                HFAScalarLayout merged = HFAScalarLayout.EMPTY;
                for (MemoryLayout member : ul.memberLayouts()) {
                    HFAScalarLayout memberLayout = hfaScalarLayoutInternal(member);
                    if (!merged.compatibleWith(memberLayout)) {
                        throw NotAnHFAError.INSTANCE;
                    }
                    if (memberLayout.count() > merged.count()) {
                        merged = memberLayout;
                    }
                }
                yield merged;
            }
            case SequenceLayout sl -> {
                if (sl.elementCount() == 0) {
                    // a non-empty aggregate (see first case) may not have a zero-length sequence
                    throw NotAnHFAError.INSTANCE;
                }
                HFAScalarLayout elementLayout = hfaScalarLayoutInternal(sl.elementLayout());
                long newCount = elementLayout.count() * sl.elementCount();
                yield new HFAScalarLayout(elementLayout.layout(), newCount);
            }
            case ValueLayout vl -> {
                TypeClass argClass = classifyValueType(vl);
                if (argClass != FLOAT) {
                    throw NotAnHFAError.INSTANCE;
                }
                yield new HFAScalarLayout(vl, 1);
            }
            case PaddingLayout _ -> throw NotAnHFAError.INSTANCE;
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
