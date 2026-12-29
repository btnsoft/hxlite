import haxe.macro.Context;

class Main {
	static macro function fromMacro() return macro $v{Both.name() + "," + Plain.name()};
	static macro function paths() {
		var l = ["Both.hx", "Plain.hx", "Both.macro.hx", "pack/Only.hx", "pack/Only.eval.hx", "Other.hx", "Other.js.hx"];
		return macro $v{[for (n in l) n + " -> " + try StringTools.replace("/" + Context.resolvePath(n), "/./", "/") catch (e:Dynamic) "no"]};
	}
	static function main() {
		#if !macro
		trace(Both.name(), Plain.name(), pack.Only.name());
		#end
		trace(fromMacro());
		for (s in (paths() : Array<String>)) trace(s);
	}
}
