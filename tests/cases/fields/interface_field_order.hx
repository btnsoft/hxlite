interface Shape {
	var size(get, never):Int;
	function area():Int;
	var kind:String;
	function build():Void;
}

class Box implements Shape {}

class Main {
	static function main() {}
}
