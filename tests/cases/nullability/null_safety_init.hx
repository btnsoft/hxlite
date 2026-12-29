@:nullSafety
class Main {
	var set:String;
	var other:Null<String>;
	var half:String;
	function new(b:Bool) {
		set = "x";
		if (b) half = "y" else other = "z";
	}
	static function main() new Main(true);
}
