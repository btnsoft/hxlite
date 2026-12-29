class A { public function new() { trace("A"); } }
class B extends A { var y = i("y"); public static function i(s) { trace(s); return 5; } }
class C extends B { var z = B.i("z"); }
class D extends C { public function new() { trace("D"); super(); trace("end"); } }
class Main { static function main() { new D(); new C(); } }
