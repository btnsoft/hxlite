enum abstract Dir(Int) { var N = 0; var S = 1; public static function iterator():Iterator<Dir> return [N, S].iterator(); public static function keyValueIterator() return ["a" => N].keyValueIterator(); }
class K { public static function iterator() return 0...3; }
class Main { static function main() { for (d in Dir) trace(d); for (k => v in Dir) trace(k, v); for (i in K) trace(i); trace([for (d in Dir) d]); } }
