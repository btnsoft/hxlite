class Main {
	static function main() {
		var p = new sys.io.Process("true", []);
		Sys.println(p.exitCode());
		try p.stdin.writeByte(1) catch (_:haxe.io.Eof) Sys.println("EOF");
		p.close();
	}
}
