class A<T> { public function new() {} }
abstract B<T>(A<T>) { public inline function new() this = new A(); public inline function f():C<T> return new C(this); }
class C<T> { public inline function new(d) {} }
class Main { static function main() { var b = new B<Int>(); var c = b.f(); trace(1); } }
