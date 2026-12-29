abstract E(Int) { @:arrayAccess function get(i:Int) return 1; public function new() this = 1; }
class Main { static function main() { var e = new E(); e[2]++; } }
