class Main {
	static function main() {
		try new sys.io.Process("true", [], true) catch (e:Dynamic) Sys.println(e);
		var p = new sys.io.Process("true", [], false);
		try p.exitCode(false) catch (e:Dynamic) Sys.println(e);
		Sys.println(p.exitCode(true));
		p.close();
	}
}
