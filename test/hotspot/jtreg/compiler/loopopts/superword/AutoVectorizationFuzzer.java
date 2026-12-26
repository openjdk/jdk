/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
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

/*
 * @test
 * @bug 8400749
 * @key randomness
 * @summary Use the template framework library to generate random loops that
 *          might get auto vectorized.
 * @modules java.base/jdk.internal.misc
 * @modules jdk.incubator.vector
 * @library /test/lib /
 * @compile ../../lib/verify/Verify.java
 * @run driver ${test.main.class}
 */

package compiler.loopopts.superword;

import java.util.List;
import java.util.ArrayList;
import java.util.Set;
import java.util.Random;
import java.util.Collections;
import jdk.test.lib.Utils;
import java.util.stream.Collectors;
import java.util.stream.IntStream;

import compiler.lib.compile_framework.*;
import compiler.lib.template_framework.Template;
import compiler.lib.template_framework.TemplateToken;
import static compiler.lib.template_framework.Template.scope;
import static compiler.lib.template_framework.Template.let;
import static compiler.lib.template_framework.Template.$;
import compiler.lib.template_framework.library.CodeGenerationDataNameType;
import compiler.lib.template_framework.library.Expression;
import compiler.lib.template_framework.library.Expression.Nesting;
import compiler.lib.template_framework.library.Operations;
import compiler.lib.template_framework.library.PrimitiveType;
import compiler.lib.template_framework.library.TestFrameworkClass;
import static compiler.lib.template_framework.library.CodeGenerationDataNameType.PRIMITIVE_TYPES;
import static compiler.lib.template_framework.library.CodeGenerationDataNameType.SCALAR_NUMERIC_TYPES;

// TODO: desc
// Idea Statement DAG:
//   Value: variable
//   Statement:
//     Definition: assign value to variable
//       Source: constant, iv, invariant, load, other recurrence variable?
//       Expression: compute value
//     Sink: store or reduction, maybe other recurrence variable?
// Test Case:
//   MethodDefinition
//     Parameters
//     LoopShape
//       Body: statement DAG
//   Invocation/Verification
//
public class AutoVectorizationFuzzer {
    private static final Random RANDOM = Utils.getRandomInstance();

    sealed interface Source permits IVSource, InvariantSource, LoadSource {}
    record IVSource() implements Source {}
    record InvariantSource() implements Source {}
    record LoadSource() implements Source {}

    // Variable names that hold values.
    record Value(int id, CodeGenerationDataNameType type) {
        String name() {
            return "v" + id;
        }
    }

    sealed interface Statement permits Definition, Sink {}

    sealed interface Definition  extends Statement {
        Value result();
    }

    record SourceDefinition(Value result, Source source) implements Definition {}

    record ExpressionDefinition(Value result, Expression expression, List<Value> arguments) implements Definition {}

    sealed interface Sink extends Statement permits StoreSink, ReductionSink {}

    record StoreSink(Value value) implements Sink {}
    record ReductionSink(Value value) implements Sink {}

    record LoopBody(List<Statment> statements) {}

    public static void main(String[] args) {
        // Create a new CompileFramework instance.
        CompileFramework comp = new CompileFramework();

        // Add a java source file.
        comp.addJavaSourceCode("compiler.igvn.templated.AutoVectorizationFuzzerInnerTest", generate(comp));

        // Compile the source file.
        comp.compile("--add-modules=jdk.incubator.vector");

        // compiler.igvn.templated.InnterTest.main(new String[] {});
        comp.invoke("compiler.igvn.templated.AutoVectorizationFuzzerInnerTest", "main", new Object[] {new String[] {
            "--add-modules=jdk.incubator.vector",
            "--add-opens", "jdk.incubator.vector/jdk.incubator.vector=ALL-UNNAMED",
            "--add-opens", "java.base/java.lang=ALL-UNNAMED",
            "-XX:+IgnoreUnrecognizedVMOptions", "-XX:CompileTaskTimeout=10000"
        }});
    }

    // Generate a Java source file as String
    public static String generate(CompileFramework comp) {
        // Generate a list of test methods.
        List<TemplateToken> tests = new ArrayList<>();

        // We are going to use some random numbers in our tests, so import some good methods for that.
        tests.add(PrimitiveType.generateLibraryRNG());

        var testTemplate = Template.make("", (Expression expression) -> {
            //List<MethodArgument> methodArguments = new ArrayList<>();
            //List<Object> expressionArguments = new ArrayList<>();
            //for (CodeGenerationDataNameType type : expression.argumentTypes) {
            //    switch (RANDOM.nextInt(2)) {
            //        case 0 -> {
            //            String name = $("arg" + methodArguments.size());
            //            methodArguments.add(new MethodArgument(name, type));
            //            expressionArguments.add(name);
            //        }
            //        default -> {
            //            expressionArguments.add(type.con());
            //        }
            //    }
            //}
            return scope(
                """
                // blub
                """
                //let("methodArguments",
                //    methodArguments.stream().map(ma -> ma.name).collect(Collectors.joining(", "))),
                //let("methodArgumentsWithTypes",
                //    methodArguments.stream().map(ma -> ma.type + " " + ma.name).collect(Collectors.joining(", "))),
                //"""
                //@Test
                //public static void $primitiveConTest() {
                //    // In each iteration, generate new random values for the method arguments.
                //""",
                //methodArguments.stream().map(ma -> valueTemplate.asToken(ma.name, ma.type)).toList(),
                //"""
                //    Object v0 = ${primitiveConTest}_compiled(#methodArguments);
                //    Object v1 = ${primitiveConTest}_reference(#methodArguments);
                //""",
                //expression.info.isResultDeterministic ? "Verify.checkEQ(v0, v1);\n" : "// could fail - don't verify.\n",
                //"""
                //}

                //@DontInline
                //public static Object ${primitiveConTest}_compiled(#methodArgumentsWithTypes) {
                //""",
                //// The arguments now have the bottom_type. Constrain the ranges and bits.
                //methodArguments.stream().map(ma -> constrainArgumentTemplate.asToken(ma.name)).toList(),
                //// Generate the body with the expression, and calling the checksum.
                //bodyTemplate.asToken(expression, expressionArguments, $("checksum")),
                //"""
                //}

                //@DontCompile
                //public static Object ${primitiveConTest}_reference(#methodArgumentsWithTypes) {
                //""",
                //methodArguments.stream().map(ma -> constrainArgumentTemplate.asToken(ma.name)).toList(),
                //bodyTemplate.asToken(expression, expressionArguments, $("checksum")),
                //"""
                //}

                //""",
                //methodArguments.stream().map(ma -> constrainArgumentMethodTemplate.asToken(ma.name, ma.type)).toList(),
                //checksumTemplate.asToken(expression, $("checksum"))
            );
        });

        // Generate expressions with the primitive types.
        for (PrimitiveType type : PRIMITIVE_TYPES) {
            // Prmitive expressions are most important, so let's create many expressions per output type.
            for (int i = 0; i < 10; i++) {
                // The depth determines roughly how many operations are going to be used in the expression.
                int depth = RANDOM.nextInt(1, 20);
                Expression expression = Expression.nestRandomly(type, Operations.PRIMITIVE_OPERATIONS, depth, Nesting.EXACT);
                tests.add(testTemplate.asToken(expression));
            }
        }

        // Generate expressions with any scalar numeric types.
        for (CodeGenerationDataNameType type : SCALAR_NUMERIC_TYPES) {
            // The extended set of scalar numeric expressions (incl. special types such as Float16) are relevant
            // but don't currently warrant the same number amount of testing time, so we only create 2 cases
            // per type. Note: this still produces a lot of expressions, given that we have a lot of output
            // types, and even if the output type is "float", we can still use other types in the expression,
            // such as "float -> Float16 -> float". We can consider adjusting this arbitrary count in the future.
            for (int i = 0; i < 2; i++) {
                // The depth determines roughly how many operations are going to be used in the expression.
                int depth = RANDOM.nextInt(1, 20);
                Expression expression = Expression.nestRandomly(type, Operations.SCALAR_NUMERIC_OPERATIONS, depth, Nesting.EXACT);
                tests.add(testTemplate.asToken(expression));
            }
        }

        // Create the test class, which runs all tests.
        return TestFrameworkClass.render(
            // package and class name.
            "compiler.igvn.templated", "AutoVectorizationFuzzerInnerTest",
            // Set of imports.
            Set.of("compiler.lib.verify.*",
                   "java.util.Random",
                   "jdk.test.lib.Utils",
                   "compiler.lib.generators.*",
                   "jdk.incubator.vector.Float16"),
            // classpath, so the Test VM has access to the compiled class files.
            comp.getEscapedClassPathOfCompiledClasses(),
            // The list of tests.
            tests);
    }
}
