extern class Sys {
	static function print(v:Dynamic):Void;
	static function println(v:Dynamic):Void;
	static function args():Array<String>;
	static function getEnv(s:String):String;
	static function sleep(seconds:Float):Void;
	static function systemName():String;
	static function exit(code:Int):Void;
	static function time():Float;
	static function cpuTime():Float;
	static function setTimeLocale(loc:String):Bool return false;
	static function stdin():haxe.io.Input return new sys.io.FileInput(0);
	static function stdout():haxe.io.Output return new sys.io.FileOutput(1);
	static function stderr():haxe.io.Output return new sys.io.FileOutput(2);
	static function getCwd():String return sys.io.OpenFiles.cwd();
	static function programPath():String return sys.io.OpenFiles.program();
	static function executablePath():String return programPath();
	static function setCwd(s:String):Void sys.io.OpenFiles.enter(s);
	static function putEnv(s:String, v:Null<String>):Void sys.io.OpenFiles.putEnv(s, v);
	static function environment():Map<String, String> {
		var all = sys.io.OpenFiles.environment(), map = new Map<String, String>(), i = 0;
		while (i < all.length) {
			map.set(all[i], all[i + 1]);
			i += 2;
		}
		return map;
	}
	static function command(cmd:String, ?args:Array<String>):Int {
		if (args != null) {
			var windows = systemName() == "Windows";
			var parts = [windows ? StringTools.replace(cmd, "/", "\\") : cmd].concat(args);
			cmd = [for (p in parts) windows ? haxe.SysTools.quoteWinArg(p, true) : haxe.SysTools.quoteUnixArg(p)].join(" ");
		}
		return sys.io.OpenFiles.command(cmd);
	}
	static function getChar(echo:Bool):Int return sys.io.OpenFiles.key(echo);
}
