@:publicFields class A { function new() {} }
class B extends A { function new() super(); function f() return 1; }
class Main { static function main() trace(new B().f()); }
