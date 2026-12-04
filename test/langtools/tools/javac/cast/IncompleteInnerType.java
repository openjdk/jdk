/*
 * @test /nodynamiccopyright/
 * @bug 1234567
 * @summary javac allows unsound cast to inner type w/o checking enclosing type
 *
 * @compile/fail/ref=IncompleteInnerType.out -Werror -Xlint:unchecked -XDrawDiagnostics  IncompleteInnerType.java
 */

class IncompleteInnerType {
    class Outer<T> {
        interface I<U> { }

        class Inner<U> implements I<U> { }

        void testTvar(I<T> x) {
            Inner<?> inner = (Inner<?>)x; // should warn: Inner<?> in this context is really Outer<T>.Inner<?>
        }

        void testConcrete(I<String> x) {
            Inner<?> inner = (Inner<?>)x; // should warn: Inner<?> in this context is really Outer<T>.Inner<?>
        }
    }
}
