class Main {
	static function main() {
		var p = {y: 2};
		var a:{y:Null<Int>} = p, b:{?y:Int, ?z:String} = p, c:{var y(default, null):Float;} = p, d:{y:Float} = {y: 2};
		trace(a, b, c, d, p);
	}
}
