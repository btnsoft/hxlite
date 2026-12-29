import haxe.CallStack;
import haxe.Exception;
import haxe.Serializer;
import haxe.Template;
import haxe.Unserializer;

class Failure extends Exception {
	public function depth():Bool {
		var stack:CallStack = CallStack.callStack();
		return stack.asArray().length >= 0;
	}
}

/* Writes no references. */
class Flat extends Serializer {
	public var asked = 0;

	override function serializeRef(v:Dynamic):Bool {
		asked++;
		return false;
	}

	public function strings():Int return scount + [for (key in shash.keys()) key].length;
}

class Reader extends Unserializer {
	public function known():Int return cache.length + scache.length;

	public function first():Int return get(0);
}

class Page extends Template {
	public function depth():Int return stack.length;
}

class Main {
	static function main() {
		Sys.println(new Failure("a").depth());

		var shared = [1];
		var flat = new Flat();
		flat.useCache = true;
		flat.serialize([shared, shared]);
		flat.serialize("a");
		flat.serialize("a");
		Sys.println(flat.toString() + " " + (flat.asked > 0) + " " + flat.strings());

		var reader = new Reader("ay1:ay1:bh");
		Sys.println(String.fromCharCode(reader.first()) + reader.unserialize() + " " + reader.known());

		var page = new Page("::foreach items::::name::=::__current__.name::,::end::::title::");
		Sys.println(page.execute({title: "t", items: [{name: "a"}, {name: "b"}]}) + " " + page.depth());
	}
}
