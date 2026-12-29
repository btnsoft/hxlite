import haxe.macro.Context;

class Main {
	static macro function find(names:Array<String>) {
		var out = [for (name in names) name + " -> " + try StringTools.replace("/" + Context.resolvePath(name), "/./", "/") catch (e:Dynamic) "no: " + e];
		return macro $v{out};
	}
	static macro function read(name:String) return macro $v{StringTools.trim(sys.io.File.getContent(Context.resolvePath(name)))};
	static function main() {
		var all:Array<String> = find([
			"Main.hx", "one", "one/Note.hx", "Note.hx", "one/deep", "one/deep/X.hx", "one/", "one//deep", "one/deep/", "./Main.hx", "main.hx",
			"one/note.hx", "one/deep/../Note.hx", "one/deep/..", "", ".", "..", "one/none", "none/Note.hx"
		]);
		for (s in all) trace(s);
		trace(read("one/Note.hx"));
	}
}
