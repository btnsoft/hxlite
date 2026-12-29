class Main {
	static var haxe = {Log: {trace: write}};

	static function write(n:Int, info:haxe.PosInfos):Int {
		Sys.println(info.methodName + "/" + info.lineNumber + " " + n + " " + info.customParams);
		return n + 1;
	}

	static function main() {
		Sys.println(trace(5));
		trace(7, "hello", 8);
	}
}
