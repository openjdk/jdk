/*
 * @test /nodynamiccopyright/
 * @bug 8384096
 * @summary Check that disjoint types are treated as such regardless of unbounded wildcards
 * @compile/fail/ref=DisjointUnbound.out -XDrawDiagnostics DisjointUnbound.java
 */
class DisjointUnbound {
    static class Parent<A> {}
    static class Child<X extends Number> extends Parent<X> {}

    Child<?> test(Parent<String> p) {
        return (Child<?>) p;
    }

    boolean testPattern(Parent<String> p) {
        return p instanceof Child<?> c;
    }
}
