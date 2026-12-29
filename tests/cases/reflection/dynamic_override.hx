class A { public function new() { trace(f()); } public dynamic function f() return 1; public dynamic function g() return 10; }
class B extends A { override function f() return 2; }
class C extends A { public function new() { super(); trace(f()); f = () -> 7; trace(f()); } override dynamic function f() return 3; }
class D extends C { override function g() return f() + 20; }
class Main { static function main() { trace(new A().f()); trace(new B().f()); trace(new C().f()); trace(new D().g()); trace(new B().g()); var b:A = new B(); trace(Reflect.fields(b)); trace(Type.getInstanceFields(B)); } }
