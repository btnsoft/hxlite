class Main { macro static function m(e) { var s = "x"; return macro $v{s}; } static function f(i:Int) {} static function main() { f(m(1)); } }
