/*
 * Copyright (c) 2016, 2026, Oracle and/or its affiliates. All rights reserved.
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
 *
 */

#ifndef SHARE_JFR_RECORDER_CHECKPOINT_TYPES_TRACEID_JFRTRACEIDMACROS_HPP
#define SHARE_JFR_RECORDER_CHECKPOINT_TYPES_TRACEID_JFRTRACEIDMACROS_HPP

/**
 *
 * If a traceid is used, depending on epoch, either the first or the second bit is tagged.
 * If a class member (method) is used, either the third or fourth bit is tagged.
 * Which bit to set is a function of the epoch. This allows for concurrent tagging.
 *
 * We also tag individual methods by using the _trace_flags field,
 * (see jfr/support/jfrTraceIdExtension.hpp for details)
 *
 */

// the following are defined in jfr/support/jfrKlassExtension.hpp
//
// #define JDK_JFR_EVENT_SUBKLASS                 16
// #define JDK_JFR_EVENT_KLASS                    32
// #define EVENT_HOST_KLASS                       64

// static bits
#define EPOCH_0_CLEARED_META_BIT                  BIT
#define EPOCH_1_CLEARED_META_BIT                  (BIT << 1)
#define LEAKP_META_BIT                            (BIT << 2)
#define TRANSIENT_META_BIT                        (BIT << 3)
#define EPOCH_0_SERIALIZED_META_BIT               (BIT << 4)
#define EPOCH_1_SERIALIZED_META_BIT               (BIT << 5)
#define STICKY_META_BIT                           (BIT << 6)
#define BLESSED_METHOD_BIT                        (JDK_JFR_EVENT_SUBKLASS)
#define TRACE_ID_SHIFT                            16
#define METHOD_ID_NUM_MASK                        ((1 << TRACE_ID_SHIFT) - 1)
#define EVENT_BITS                                (EVENT_HOST_KLASS | JDK_JFR_EVENT_KLASS | JDK_JFR_EVENT_SUBKLASS)
#define TAG_BITS                                  (EPOCH_1_METHOD_BIT | EPOCH_0_METHOD_BIT | EPOCH_1_BIT | EPOCH_0_BIT)
#define PRELOAD_TAG_BIT_STICKY                    (EPOCH_1_METHOD_BIT)
#define PRELOAD_TAG_BIT_STICKY_MASK               (~(PRELOAD_TAG_BIT_STICKY))
#define PRELOAD_TAG_BIT_BOOTLOADER                (EPOCH_0_METHOD_BIT)
#define PRELOAD_TAG_BIT_BOOTLOADER_MASK           (~(PRELOAD_TAG_BIT_BOOTLOADER))
#define PRELOAD_TAG_BITS                          (PRELOAD_TAG_BIT_STICKY | PRELOAD_TAG_BIT_BOOTLOADER)
#define PRELOAD_TAG_BITS_CLEAR_MASK               (~(PRELOAD_TAG_BITS))

// epoch relative bits
#define THIS_EPOCH_BIT                            (JfrTraceIdEpoch::this_epoch_bit())
#define PREVIOUS_EPOCH_BIT                        (JfrTraceIdEpoch::previous_epoch_bit())
#define THIS_EPOCH_METHOD_BIT                     (JfrTraceIdEpoch::this_epoch_method_bit())
#define PREVIOUS_EPOCH_METHOD_BIT                 (JfrTraceIdEpoch::previous_epoch_method_bit())
#define THIS_EPOCH_METHOD_AND_CLASS_BITS          (JfrTraceIdEpoch::this_epoch_method_and_class_bits())
#define PREVIOUS_EPOCH_METHOD_AND_CLASS_BITS      (JfrTraceIdEpoch::previous_epoch_method_and_class_bits())

// Pass true to select the serialized bit for the previous epoch or false for the current epoch.
#define SERIALIZED_META_BIT(use_previous_epoch)   (EPOCH_0_SERIALIZED_META_BIT << ((use_previous_epoch) ? JfrTraceIdEpoch::previous() : JfrTraceIdEpoch::current()))

// operators
#define TRACE_ID(ptr)                             ((ptr)->trace_id())
#define TRACE_ID_TAG_PREDICATE(ptr, bits)         ((ptr)->jfr_trace_flags().has_tag(bits))
#define TRACE_ID_META_PREDICATE(ptr, bits)        ((ptr)->jfr_trace_flags().has_meta(bits))
#define TRACE_ID_TAG_OR_META(ptr, tag_bits, meta_bits) ((ptr)->jfr_trace_flags().has_tag_or_meta(tag_bits, meta_bits))
#define TRACE_ID_TAG(ptr, bits)                   ((ptr)->jfr_trace_flags().set_tag(bits))
#define TRACE_ID_MASK_CLEAR(ptr, mask)            ((ptr)->jfr_trace_flags().mask_tag(static_cast<u1>(mask)))
#define TRACE_ID_META_TAG(ptr, bits)              ((ptr)->jfr_trace_flags().set_meta(bits))
#define TRACE_ID_META_MASK_CLEAR(ptr, mask)       ((ptr)->jfr_trace_flags().mask_meta(static_cast<u1>(mask)))
#define METHOD_ID(kls, method)                    ((TRACE_ID(kls) << TRACE_ID_SHIFT) | (method)->orig_method_idnum())
#define METHOD_FLAG_TAG(method, bits)             TRACE_ID_TAG(method, bits)
#define METHOD_META_TAG(method, bits)             TRACE_ID_META_TAG(method, bits)
#define METHOD_FLAG_CLEAR(method, bits)           TRACE_ID_MASK_CLEAR(method, ~(bits))
#define METHOD_META_MASK_CLEAR(method, mask)      TRACE_ID_META_MASK_CLEAR(method, mask)
#define PRELOAD_TAG_BITS_OF(ptr)                  ((ptr)->jfr_trace_flags().tag() & PRELOAD_TAG_BITS)

// predicates
#define USED_THIS_EPOCH(ptr)                      (TRACE_ID_TAG_OR_META(ptr, THIS_EPOCH_BIT, STICKY_META_BIT | TRANSIENT_META_BIT))
#define NOT_USED_THIS_EPOCH(ptr)                  (!(USED_THIS_EPOCH(ptr)))
#define USED_PREVIOUS_EPOCH(ptr)                  (TRACE_ID_TAG_OR_META(ptr, PREVIOUS_EPOCH_BIT, STICKY_META_BIT | TRANSIENT_META_BIT))
#define USED_ANY_EPOCH(ptr)                       (TRACE_ID_TAG_OR_META(ptr, EPOCH_1_BIT | EPOCH_0_BIT, STICKY_META_BIT | TRANSIENT_META_BIT))
#define METHOD_USED_THIS_EPOCH(kls)               (TRACE_ID_TAG_OR_META(kls, THIS_EPOCH_METHOD_BIT, STICKY_META_BIT))
#define METHOD_NOT_USED_THIS_EPOCH(kls)           (!(METHOD_USED_THIS_EPOCH(kls)))
#define METHOD_USED_PREVIOUS_EPOCH(kls)           (TRACE_ID_TAG_OR_META(kls, PREVIOUS_EPOCH_METHOD_BIT, STICKY_META_BIT))
#define METHOD_USED_ANY_EPOCH(kls)                (TRACE_ID_TAG_PREDICATE(kls, EPOCH_1_METHOD_BIT | EPOCH_0_METHOD_BIT))
#define METHOD_AND_CLASS_USED_THIS_EPOCH(kls)     (TRACE_ID_TAG_PREDICATE(kls, THIS_EPOCH_METHOD_AND_CLASS_BITS))
#define METHOD_AND_CLASS_USED_PREVIOUS_EPOCH(kls) (TRACE_ID_TAG_PREDICATE(kls, PREVIOUS_EPOCH_METHOD_AND_CLASS_BITS))
#define METHOD_AND_CLASS_USED_ANY_EPOCH(kls)      (METHOD_USED_ANY_EPOCH(kls) && USED_ANY_EPOCH(kls))
#define METHOD_FLAG_USED_THIS_EPOCH(method)       (TRACE_ID_TAG_OR_META(method, THIS_EPOCH_BIT, STICKY_META_BIT | TRANSIENT_META_BIT))
#define METHOD_FLAG_NOT_USED_THIS_EPOCH(method)   (!(METHOD_FLAG_USED_THIS_EPOCH(method)))
#define METHOD_FLAG_USED_PREVIOUS_EPOCH(method)   (TRACE_ID_TAG_OR_META(method, PREVIOUS_EPOCH_BIT, STICKY_META_BIT | TRANSIENT_META_BIT))
#define METHOD_FLAG_USED_PREVIOUS_EPOCH_BIT(method) (TRACE_ID_TAG_PREDICATE(method, PREVIOUS_EPOCH_BIT))
#define METHOD_FLAG_NOT_USED_PREVIOUS_EPOCH(method) (!(METHOD_FLAG_USED_PREVIOUS_EPOCH(method)))
#define IS_METHOD_BLESSED(method)                 (TRACE_ID_TAG_PREDICATE(method, BLESSED_METHOD_BIT))
#define HAS_PRELOAD_TAG_BIT_STICKY(ptr)           (TRACE_ID_TAG_PREDICATE(ptr, PRELOAD_TAG_BIT_STICKY))
#define HAS_PRELOAD_TAG_BIT_BOOTLOADER(ptr)       (TRACE_ID_TAG_PREDICATE(ptr, PRELOAD_TAG_BIT_BOOTLOADER))

// setters
#define SET_USED_THIS_EPOCH(ptr)                  (TRACE_ID_TAG(ptr, THIS_EPOCH_BIT))
#define SET_METHOD_AND_CLASS_USED_THIS_EPOCH(kls) (TRACE_ID_TAG(kls, THIS_EPOCH_METHOD_AND_CLASS_BITS))
#define SET_METHOD_FLAG_USED_THIS_EPOCH(method)   (METHOD_FLAG_TAG(method, THIS_EPOCH_BIT))
#define PREVIOUS_EPOCH_METHOD_AND_CLASS_BIT_MASK  (~(PREVIOUS_EPOCH_METHOD_BIT | PREVIOUS_EPOCH_BIT))
#define CLEAR_PREVIOUS_EPOCH_METHOD_AND_CLASS(kls) (TRACE_ID_MASK_CLEAR(kls, PREVIOUS_EPOCH_METHOD_AND_CLASS_BIT_MASK))
#define CLEAR_PREVIOUS_EPOCH_METHOD_FLAG(method)  (METHOD_FLAG_CLEAR(method, PREVIOUS_EPOCH_BIT))
#define BLESS_METHOD(method)                      (METHOD_FLAG_TAG(method, BLESSED_METHOD_BIT))
#define SET_PRELOAD_TAG_BIT_STICKY(ptr)           (TRACE_ID_TAG(ptr, PRELOAD_TAG_BIT_STICKY))
#define CLEAR_PRELOAD_TAG_BIT_STICKY(ptr)         (TRACE_ID_MASK_CLEAR(ptr, PRELOAD_TAG_BIT_STICKY_MASK))
#define SET_PRELOAD_TAG_BIT_BOOTLOADER(ptr)       (TRACE_ID_TAG(ptr, PRELOAD_TAG_BIT_BOOTLOADER))
#define CLEAR_PRELOAD_TAG_BIT_BOOTLOADER(ptr)     (TRACE_ID_MASK_CLEAR(ptr, PRELOAD_TAG_BIT_BOOTLOADER_MASK))

// types
#define IS_JDK_JFR_EVENT_KLASS(kls)               (TRACE_ID_TAG_PREDICATE(kls, JDK_JFR_EVENT_KLASS))
#define IS_JDK_JFR_EVENT_SUBKLASS(kls)            (TRACE_ID_TAG_PREDICATE(kls, JDK_JFR_EVENT_SUBKLASS))
#define IS_NOT_AN_EVENT_SUB_KLASS(kls)            (!(IS_JDK_JFR_EVENT_SUBKLASS(kls)))
#define IS_EVENT_HOST_KLASS(kls)                  (TRACE_ID_TAG_PREDICATE(kls, EVENT_HOST_KLASS))
#define SET_JDK_JFR_EVENT_KLASS(kls)              (TRACE_ID_TAG(kls, JDK_JFR_EVENT_KLASS))
#define SET_JDK_JFR_EVENT_SUBKLASS(kls)           (TRACE_ID_TAG(kls, JDK_JFR_EVENT_SUBKLASS))
#define JDK_JFR_EVENT_SUBKLASS_MASK               (~(JDK_JFR_EVENT_SUBKLASS))
#define CLEAR_JDK_JFR_EVENT_SUBKLASS(kls)         (TRACE_ID_MASK_CLEAR(kls, JDK_JFR_EVENT_SUBKLASS_MASK))
#define SET_EVENT_HOST_KLASS(kls)                 (TRACE_ID_TAG(kls, EVENT_HOST_KLASS))
#define EVENT_KLASS_MASK(kls)                     ((kls)->jfr_trace_flags().tag() & EVENT_BITS)

// meta
#define PREVIOUS_EPOCH_META_MASK                  (~(SERIALIZED_META_BIT(true) | TRANSIENT_META_BIT | LEAKP_META_BIT))
#define SET_LEAKP(ptr)                            (TRACE_ID_META_TAG(ptr, LEAKP_META_BIT))
#define SET_TIMING_BIT(ptr)                       (SET_LEAKP(ptr))
#define IS_LEAKP(ptr)                             (TRACE_ID_META_PREDICATE(ptr, LEAKP_META_BIT))
#define HAS_TIMING_BIT(ptr)                       (IS_LEAKP(ptr))
#define IS_NOT_LEAKP(ptr)                         (!(IS_LEAKP(ptr)))
#define HAS_NOT_TIMING_BIT(ptr)                   (IS_NOT_LEAKP(ptr))
#define SET_TRANSIENT(ptr)                        (TRACE_ID_META_TAG(ptr, TRANSIENT_META_BIT))
#define IS_TRANSIENT(ptr)                         (TRACE_ID_META_PREDICATE(ptr, TRANSIENT_META_BIT))
#define IS_NOT_TRANSIENT(ptr)                     (!(IS_TRANSIENT(ptr)))
#define IS_SERIALIZED(ptr, use_previous_epoch)    (TRACE_ID_META_PREDICATE(ptr, SERIALIZED_META_BIT(use_previous_epoch)))
#define IS_NOT_SERIALIZED(ptr, use_previous_epoch) (!(IS_SERIALIZED(ptr, use_previous_epoch)))
#define IS_SERIALIZED_THIS_EPOCH(ptr)             (IS_SERIALIZED(ptr, false))
#define IS_SERIALIZED_PREVIOUS_EPOCH(ptr)         (IS_SERIALIZED(ptr, true))
#define IS_NOT_SERIALIZED_PREVIOUS_EPOCH(ptr)     (IS_NOT_SERIALIZED(ptr, true))
#define SET_SERIALIZED(ptr, use_previous_epoch)   (TRACE_ID_META_TAG(ptr, SERIALIZED_META_BIT(use_previous_epoch)))
#define HAS_STICKY_BIT(ptr)                       (TRACE_ID_META_PREDICATE(ptr, STICKY_META_BIT))
#define HAS_NOT_STICKY_BIT(ptr)                   (!(HAS_STICKY_BIT(ptr)))
#define SET_STICKY_BIT(ptr)                       (TRACE_ID_META_TAG(ptr, STICKY_META_BIT))
#define IS_THIS_EPOCH_CLEARED_BIT_SET(ptr)        (TRACE_ID_META_PREDICATE(ptr, THIS_EPOCH_BIT))
#define IS_PREVIOUS_EPOCH_CLEARED_BIT_SET(ptr)    (TRACE_ID_META_PREDICATE(ptr, PREVIOUS_EPOCH_BIT))
#define SHOULD_TAG(ptr)                           (NOT_USED_THIS_EPOCH(ptr))
#define SHOULD_TAG_KLASS_METHOD(ptr)              (METHOD_NOT_USED_THIS_EPOCH(ptr))
#define CLEAR_SERIALIZED_PREVIOUS_EPOCH(ptr)      (TRACE_ID_META_MASK_CLEAR(ptr, PREVIOUS_EPOCH_META_MASK))
#define SET_PREVIOUS_EPOCH_CLEARED_BIT(ptr)       (TRACE_ID_META_TAG(ptr, PREVIOUS_EPOCH_BIT))
#define IS_THIS_EPOCH_CLEARED(ptr)                (TRACE_ID_TAG_PREDICATE(ptr, THIS_EPOCH_BIT))
#define IS_PREVIOUS_EPOCH_CLEARED(ptr)            (TRACE_ID_TAG_PREDICATE(ptr, PREVIOUS_EPOCH_BIT))
#define SET_METHOD_SERIALIZED(method, use_previous_epoch) (METHOD_META_TAG(method, SERIALIZED_META_BIT(use_previous_epoch)))
#define METHOD_IS_SERIALIZED(method, use_previous_epoch) (TRACE_ID_META_PREDICATE(method, SERIALIZED_META_BIT(use_previous_epoch)))
#define METHOD_IS_NOT_SERIALIZED(method, use_previous_epoch) (!(METHOD_IS_SERIALIZED(method, use_previous_epoch)))
#define METHOD_IS_SERIALIZED_THIS_EPOCH(method)   (METHOD_IS_SERIALIZED(method, false))
#define METHOD_IS_SERIALIZED_PREVIOUS_EPOCH(method) (METHOD_IS_SERIALIZED(method, true))
#define METHOD_IS_NOT_SERIALIZED_PREVIOUS_EPOCH(method) (METHOD_IS_NOT_SERIALIZED(method, true))
#define SET_METHOD_STICKY_BIT(method)             (METHOD_META_TAG(method, STICKY_META_BIT))
#define METHOD_HAS_STICKY_BIT(method)             (TRACE_ID_META_PREDICATE(method, STICKY_META_BIT))
#define METHOD_HAS_NOT_STICKY_BIT(method)         (!(METHOD_HAS_STICKY_BIT(method)))
#define SET_METHOD_LEAKP(method)                  (METHOD_META_TAG(method, LEAKP_META_BIT))
#define METHOD_IS_LEAKP(method)                   (TRACE_ID_META_PREDICATE(method, LEAKP_META_BIT))
#define METHOD_IS_NOT_LEAKP(method)               (!(METHOD_IS_LEAKP(method)))
#define SET_METHOD_TRANSIENT(method)              (METHOD_META_TAG(method, TRANSIENT_META_BIT))
#define METHOD_IS_TRANSIENT(method)               (TRACE_ID_META_PREDICATE(method, TRANSIENT_META_BIT))
#define METHOD_IS_NOT_TRANSIENT(method)           (!(METHOD_IS_TRANSIENT(method)))
#define CLEAR_METHOD_SERIALIZED_PREVIOUS_EPOCH(method) (METHOD_META_MASK_CLEAR(method, PREVIOUS_EPOCH_META_MASK))
#define SET_PREVIOUS_EPOCH_METHOD_CLEARED_BIT(ptr) (METHOD_META_TAG(ptr, PREVIOUS_EPOCH_BIT))
#define CLEAR_LEAKP(ptr)                          (TRACE_ID_META_MASK_CLEAR(ptr, (~(LEAKP_META_BIT))))
#define CLEAR_TIMING_BIT(ptr)                     (CLEAR_LEAKP(ptr))
#define CLEAR_LEAKP_METHOD(method)                (METHOD_META_MASK_CLEAR(method, (~(LEAKP_META_BIT))))
#define CLEAR_STICKY_BIT(ptr)                     (TRACE_ID_META_MASK_CLEAR(ptr, (~(STICKY_META_BIT))))
#define CLEAR_STICKY_BIT_METHOD(method)           (METHOD_META_MASK_CLEAR(method, (~(STICKY_META_BIT))))
#define CLEAR_THIS_EPOCH_CLEARED_BIT(ptr)         (TRACE_ID_META_MASK_CLEAR(ptr,(~(THIS_EPOCH_BIT))))
#define CLEAR_THIS_EPOCH_METHOD_CLEARED_BIT(ptr)  (METHOD_META_MASK_CLEAR(ptr,(~(THIS_EPOCH_BIT))))
#define IS_THIS_EPOCH_METHOD_CLEARED(ptr)         (TRACE_ID_TAG_PREDICATE(ptr, THIS_EPOCH_BIT))
#define IS_PREVIOUS_EPOCH_METHOD_CLEARED(ptr)     (TRACE_ID_TAG_PREDICATE(ptr, PREVIOUS_EPOCH_BIT))
#define IS_THIS_EPOCH_METHOD_CLEARED_BIT_SET(ptr) (TRACE_ID_META_PREDICATE(ptr, THIS_EPOCH_BIT))
#define IS_PREVIOUS_EPOCH_METHOD_CLEARED_BIT_SET(ptr) (TRACE_ID_META_PREDICATE(ptr, PREVIOUS_EPOCH_BIT))

#endif // SHARE_JFR_RECORDER_CHECKPOINT_TYPES_TRACEID_JFRTRACEIDMACROS_HPP
