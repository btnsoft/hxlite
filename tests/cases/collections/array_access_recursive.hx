abstract M(Int) from Int {
	@:arrayAccess function g(i:Int):Int return i == 0 ? 7 : abstract[i - 1];
}
class Main { static function main() { var m:M = 1; trace(m[2]); } }
