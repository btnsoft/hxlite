abstract A(Int) from Int to Int { public inline function bump() this += 16; }
class Main {
	static function mk():A return 3;
	static function main() { mk().bump(); }
}
