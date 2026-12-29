enum E { A; }
class Main { static function f(c:Enum<Dynamic>) return switch c { case E | E: 1; case _: 2; } static function main() trace(f(E)); }
