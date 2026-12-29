class A {} class B {}
class Main { static function f(c:Class<Dynamic>) return switch c { case A: 1; case B: 2; case A: 3; case _: 4; } static function main() { trace(f(A), f(B), f(Main)); } }
