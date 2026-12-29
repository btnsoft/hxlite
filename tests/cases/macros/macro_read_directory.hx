import haxe.macro.Context;

class Main {
	static macro function modules(folder:String) {
		var a = [for (f in sys.FileSystem.readDirectory(folder)) if (StringTools.endsWith(f, ".hx")) f.substr(0, f.length - 3)];
		a.sort(Reflect.compare);
		return macro $v{a};
	}
	static macro function size(file:String)
		return macro $v{sys.FileSystem.stat(Context.resolvePath(file)).size};
	static macro function program()
		return macro $v{StringTools.endsWith(Sys.programPath(), "/Main.hx") && sys.FileSystem.absolutePath("x") == Sys.getCwd() + "x"};
	static macro function missing()
		return try { sys.FileSystem.readDirectory("missing"); macro null; } catch (e:String) macro $v{e};

	static function main() {
		trace(modules("data"));
		trace(size("data/A.hx"));
		trace(program());
		trace(missing());
	}
}
