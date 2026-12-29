class A<Z=B> { public function new() {} }
class B<Z=A> { public function new() {} }
class Main { static function main() trace(new A(), new B()); }
