import haxe.macro.Context;

class Main {
	static macro function find(name:String) {
		return macro $v{Context.resolvePath(name)};
	}
	static function main() {
		trace(find("nowhere/x.txt"));
	}
}
