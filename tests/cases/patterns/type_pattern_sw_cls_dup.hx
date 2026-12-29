class Main { static function f(c:Class<Dynamic>) return switch c { case String: 1; case String: 3; case _: 2; } static function main() trace(f(String)); }
