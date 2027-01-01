/*
 * @test /nodynamiccopyright/
 * @bug 8354556 8397894
 * @summary Expand value-based class warnings to java.lang.ref API
 * @compile --patch-module java.base=${test.src} RequiresIdentityHelper.java
 * @compile/fail/ref=RequiresIdentityTest.out --patch-module java.base=${test.src} -Werror -XDrawDiagnostics -Xlint:identity RequiresIdentityTest.java
 * @compile/fail/ref=RequiresIdentityTest.out --patch-module java.base=${test.src} -Werror -XDrawDiagnostics -Xlint:synchronization RequiresIdentityTest.java
 * @compile/ref=RequiresIdentityTest2.out --patch-module java.base=${test.src} -Werror -XDrawDiagnostics -Xlint:-identity RequiresIdentityTest.java
 * @compile/ref=RequiresIdentityTest2.out --patch-module java.base=${test.src} -Werror -XDrawDiagnostics -Xlint:-synchronization RequiresIdentityTest.java
 * @compile/fail/ref=RequiresIdentityTest.out --patch-module java.base=${test.src} -Werror -XDrawDiagnostics -Xlint:identity RequiresIdentityHelper.java RequiresIdentityTest.java
 * @compile/fail/ref=RequiresIdentityTest.out --patch-module java.base=${test.src} -Werror -XDrawDiagnostics -Xlint:synchronization RequiresIdentityHelper.java RequiresIdentityTest.java
 * @compile/ref=RequiresIdentityTest2.out --patch-module java.base=${test.src} -Werror -XDrawDiagnostics -Xlint:-identity RequiresIdentityHelper.java RequiresIdentityTest.java
 * @compile/ref=RequiresIdentityTest2.out --patch-module java.base=${test.src} -Werror -XDrawDiagnostics -Xlint:-synchronization RequiresIdentityHelper.java RequiresIdentityTest.java
 */

package java.lang;

@SuppressWarnings("deprecation")
public class RequiresIdentityTest extends RequiresIdentityHelper<Integer> // should warn
                                  implements RequiresIdentityHelper.RequiresIdentityInt<Integer> { // should warn
    class Box<T> {}

    RequiresIdentityHelper<Integer> field;                      // should warn
    RequiresIdentityHelper<Integer>[] field2;                   // should warn
    Box<? extends RequiresIdentityHelper<Integer>> field3;      // should warn
    Box<? super RequiresIdentityHelper<Integer>> field4;        // should warn
    RequiresIdentityHelper<Integer> field5 = new RequiresIdentityHelper<Integer>(); // two warnings here

    public RequiresIdentityTest() {}
    public RequiresIdentityTest(Integer i) {
        super(i); // should warn
    }

    void test(RequiresIdentity2<Object> ri, Integer i) { // warn on the first argument due to its enclosing type: RequiresIdentityHelper<Integer>
        RequiresIdentityHelper<Integer> localVar;     // should warn
        RequiresIdentityHelper<Integer>[] localVar2;  // should warn
        // there should be warnings for the invocations below
        ri.foo(i);
        ri.bar(i,  // warn here
               i); // and here too
        ri.gg(i);
    }

    interface I extends RequiresIdentityHelper.RequiresIdentityInt<Integer> {} // should warn

    void m(Object o) {
        RequiresIdentityHelper<?> ri = (RequiresIdentityHelper<Integer>) o; // should warn
    }

    RequiresIdentityHelper<Integer> test() { // warn
        return null;
    }

    // two warns here one for the type parameter and one for the result type
    <T extends RequiresIdentityHelper<Integer>> T test2() { return null; }

    class SomeClass<T extends RequiresIdentityHelper<Integer>> {} // warn

    record R(RequiresIdentityHelper<Integer> c) {} // warn
    record RR(R r) {}

    void m1(RequiresIdentityInt<Integer> ri) { // warn here
        if (ri instanceof RequiresIdentityInt<Integer> rii) {} // and here
    }

    void m2(RR rr) {
        if (rr instanceof RR(R(RequiresIdentityHelper<Integer> rii))) {}
    }

    <T> void m3() {}
    void m4() {
        this.<RequiresIdentityHelper<Integer>>m3();
    }

    MyIntFunction<Integer> field6 = Integer::new; // two warnings here

    class Run<T> {
        public <@jdk.internal.RequiresIdentity K> void run() {}
    }
    void m5(Runnable r) {}
    void m6() {
        m5(new Run<Object>()::<Integer>run);
    }

    void m7(Integer i, Object o) {
        RequiresIdentityHelper<Object> var1 = new <Object>RequiresIdentityHelper<Object>(i);
        RequiresIdentityHelper<Object> var2 = new <Integer>RequiresIdentityHelper<Object>(o);
        RequiresIdentityHelper<Integer> var3 = new <Object>RequiresIdentityHelper<Integer>(o);
    }

    record RecordBox<T>(String label) {}
    @SuppressWarnings("identity")
    record Wrapper(RecordBox<RequiresIdentityHelper<Integer>> box) {}

    boolean m8(@SuppressWarnings("identity") RecordBox<RequiresIdentityHelper<Integer>> box) {
        return box instanceof RecordBox<RequiresIdentityHelper<Integer>>(var label); // warning
    }

    boolean m9(@SuppressWarnings("identity") RecordBox<RequiresIdentityHelper<Integer>> box) {
        return box instanceof RecordBox(var label); // warning
    }

    boolean m10(Wrapper wrapper) {
        return switch (wrapper) {
            case Wrapper(RecordBox<RequiresIdentityHelper<Integer>>(var label)) -> true; // warning
            default -> false;
        };
    }

    boolean m11(RecordBox<RequiresIdentityHelper<String>> box) {
        return box instanceof RecordBox<RequiresIdentityHelper<String>>(var label); // no warning
    }

    @SuppressWarnings("identity")
    boolean m12(RecordBox<RequiresIdentityHelper<Integer>> box) {
        return box instanceof RecordBox<RequiresIdentityHelper<Integer>>(var label); // no warning (suppression)
    }

    void m13(@SuppressWarnings("identity") RecordBox<RequiresIdentityHelper<Integer>> box,
             @SuppressWarnings("identity") RequiresIdentityHelper<Integer>[] array) {
        boolean var1 = box instanceof RecordBox<RequiresIdentityHelper<Integer>>; // warning
        boolean var2 = box instanceof RecordBox<RequiresIdentityHelper<Integer>> b; // warning
        boolean var3 = array instanceof RequiresIdentityHelper<Integer>[]; // warning
    }

    interface Getter<T> {
        T get(java.lang.ref.WeakReference<T> ref);
    }

    // Here only the qualifiers require warnings. The case that checks target typing-based warnings is covered by field6.
    Getter<Integer> field7 = java.lang.ref.WeakReference<Integer>::get; // warning
    java.util.function.Supplier<?> field8 = RequiresIdentityHelper<Integer>::new; // warning
    java.util.function.Function<String, ?> field9 = RecordBox<RequiresIdentityHelper<Integer>>::new; // warning
    Getter<String> field10 = java.lang.ref.WeakReference<String>::get; // no warning

    @SuppressWarnings("identity")
    Getter<Integer> field11 = java.lang.ref.WeakReference<Integer>::get; // no warning (suppression)

    void m14(@SuppressWarnings("identity") java.lang.ref.WeakReference<Integer> ref) {
        java.util.function.Supplier<Integer> var1 = ref::get; // no warning
    }

    // Both the target and the qualifier require identity.
    // Warn once at the declaration and once at the constructor reference.
    java.util.function.Supplier<RequiresIdentityHelper<Integer>> field12 = // warning
            RequiresIdentityHelper<Integer>::new; // warning

    // Warnings about inference including anonymous class definitions (ensuring at most once)
    void m15(java.util.Map<Integer, String> m) {
        new java.util.WeakHashMap<>(m); // warning
        java.util.List.of(new java.util.WeakHashMap<>(m)); // warning
        java.util.List.of(new java.util.WeakHashMap<>(m) {}); // warning
        java.util.List<java.util.Map<Integer, String>> var1 =
                java.util.List.of(new java.util.WeakHashMap<>()); // warning
        java.util.List<java.util.Map<Integer, String>> var2 =
                java.util.List.<java.util.Map<Integer, String>>of(new java.util.WeakHashMap<>()); // warning
        java.util.List<java.util.Map<String, String>> var3 =
                java.util.List.of(new java.util.WeakHashMap<>()); // no warning
    }

    // Warnings on both the inferred type argument and the value that is going to be weakly referenced.
    void m16(Integer i) {
        java.util.List.of(new java.lang.ref.WeakReference<>(i)); // two warnings
        java.util.List.of(new java.lang.ref.WeakReference<>(java.util.Optional.of(1))); // two warnings
        java.util.List.of(new java.lang.ref.WeakReference<>("")); // no warning
    }

    @SuppressWarnings("identity")
    void m17() {
        java.util.List.of(new java.lang.ref.WeakReference<>(java.util.Optional.of(1))); // no warning (suppression)
    }
}
