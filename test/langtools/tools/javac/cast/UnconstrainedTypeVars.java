/*
 * @test /nodynamiccopyright/
 * @bug 8384096
 * @summary javac allows unsound cast w/o unchecked warnings if input type contains unconstrained type vars
 *
 * @compile/fail/ref=UnconstrainedTypeVars.out -Werror -Xlint:unchecked -XDrawDiagnostics  UnconstrainedTypeVars.java
 */

class UnconstrainedTypeVars {
    static class Outer<T> {
        interface I<U> { }

        class Inner<U> implements I<U> { }

        void testTvar(I<T> x) {
            Inner<?> inner = (Inner<?>)x; // should warn: Inner<?> in this context is really Outer<T>.Inner<?>
        }

        boolean testTvarPattern(I<T> x) {
            return x instanceof Inner<?> i; // should fail: Inner<?> in this context is really Outer<T>.Inner<?>
        }

        void testConcrete(I<String> x) {
            Inner<?> inner = (Inner<?>)x; // should warn: Inner<?> in this context is really Outer<T>.Inner<?>
        }

        boolean testConcretePattern(I<String> x) {
            return x instanceof Inner<?> i; // should fail: Inner<?> in this context is really Outer<T>.Inner<?>
        }
    }

    static class Parent<A> {}

    static class Child<X, Y> extends Parent<X> {
        Child<Y, Y> testTvar(Parent<Y> p) {
            return (Child<Y, Y>) p; // should warn: Child::Y is open
        }

        boolean testTvarPattern(Parent<Y> p) {
            return p instanceof Child<Y, Y> c; // should fail: Child::Y is open
        }

        Child<Y, Y> testConcrete(Parent<String> p) {
            return (Child<Y, Y>) p; // should warn: Child::Y is open
        }

        boolean testConcretePattern(Parent<String> p) {
            return p instanceof Child<Y, Y> c; // should fail: Child::Y is open
        }
    }
}
