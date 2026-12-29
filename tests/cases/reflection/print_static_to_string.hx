class P { public function new() {} public function toString() { for (i in 0...400000) [i]; return "P"; } }
class C { static function toString():Dynamic return ([new P(), 1, 2] : Array<Dynamic>); }
class Main { static function main() trace(Std.string(C)); }
