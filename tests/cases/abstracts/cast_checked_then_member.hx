abstract M(Array<Int>) {
	public function new(a) this = a;
	@:arrayAccess public function get(i:Int):Int return i < this.length ? this[i] : -1;
}
class Main {
	static function main() {
		var m = new M([1]);
		trace(m[3], (cast m : M)[3], cast (m : M)[3], cast (m)[3]);
		var n = "abc";
		trace(cast (n : String).length, cast (n).length);
	}
}
