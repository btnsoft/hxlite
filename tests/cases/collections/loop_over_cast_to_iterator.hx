abstract A(Int) from Int { @:to function i():Iterator<Int> return 0...this; }
class Main { static function main() { var a:A = 3; for (x in a) trace(x); } }
