class A {} class B {}
class Main { static function f(c:Class<Dynamic>, b:Bool) return switch c { case A if (b): 1; case B: 2; case A: 3; case _: 4; } static function main() { trace(f(A,true), f(A,false), f(B,true)); } }
