abstract Box(Array<Int>) from Array<Int> {
	@:op([]) function get(i:Int):Int;
	@:op([]) function set(i:Int, v:Int):Void;
}
class Main {
	static function main() {
		var b:Box = [1, 2];
		b[0] = 5;
		b[1] = b[0] + 1;
		trace(b[0], b[1]);
	}
}
