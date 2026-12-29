class Main {
	@:overload(function(i:Dynamic):Void {})
	static function f(i:Int) {}
	static function main() {
		f([
			1, "a"]);
	}
}
