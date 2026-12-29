class A {} class B {}
class Main { static function f(c:Array<Class<Dynamic>>) return switch c { case [A, B]: 1; case [A, A]: 2; case [A, B]: 3; case _: 4; } static function main() { trace(f([A,B]), f([A,A])); } }
