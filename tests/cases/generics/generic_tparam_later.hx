class A<X, Z=A<Int>> { public function new() {} }
class Main { static function main() trace(new A<Int>()); }
