import haxe.Int64; import haxe.Int32;
class Main { static function main() { var is = [0, 1, 5, -1, -5, 0x7fffffff, 0x80000000, 100]; for (a in is) trace([for (b in is) Int32.ucompare(a, b)]);
 var ls = [Int64.make(0, 0), Int64.make(0, 5), Int64.make(0, -5), Int64.make(-1, -1), Int64.make(-1, 0), Int64.make(5, 3), Int64.make(0x80000000, 0), Int64.make(0x7fffffff, 9), Int64.make(-7, 2)]; for (a in ls) { trace([for (b in ls) Int64.compare(a, b)]); trace([for (b in ls) Int64.ucompare(a, b)]); trace([for (b in ls) a < b]); trace([for (b in ls) a >= b]); } } }
