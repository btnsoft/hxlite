// `a ?? b` evaluates a once and b only for null, whether or not the value is used.
class Main {
	static var log:Array<String> = [];

	static function get(name:String, value:Null<Int>):Null<Int> {
		log.push(name);
		return value;
	}

	static function show(what:String) {
		Sys.println(what + ": " + log.join(" "));
		log = [];
	}

	static function main() {
		var used = get("left", 1) ?? get("right", 2);
		show("value " + used);
		used = get("left", null) ?? get("right", 2);
		show("value " + used);
		var chain = get("a", null) ?? get("b", null) ?? get("c", 3) ?? get("d", 4);
		show("chain " + chain);

		get("left", 1) ?? get("right", 2);
		show("statement");
		get("left", null) ?? get("right", 2);
		show("statement");

		if ((get("left", null) ?? get("right", 2)) == 2) show("condition");
		var text:String = "" + (get("left", 5) ?? get("right", 2));
		show("text " + text);

		var item:Null<Int> = null;
		item ??= get("filled", 8);
		item ??= get("kept", 9);
		show("assign " + item);
	}
}
