class Main { static function g(a) {} static function main() { g(cast (s) -> s.length); g({b: cast (s) -> s.length}); trace(1); } }
