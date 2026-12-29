class Main {
	static function main() {
		var p = new sys.io.Process("cat", []);
		p.stdin.writeByte(0);
		p.stdin.writeFullBytes(haxe.io.Bytes.ofHex("aa0affbb"), 1, 2);
		p.stdin.close();
		var data = haxe.io.Bytes.alloc(5);
		p.stdout.readFullBytes(data, 1, 3);
		Sys.println(data.sub(1, 3).toHex());
		try p.stdout.readByte() catch (_:haxe.io.Eof) Sys.println("EOF");
		Sys.println(p.exitCode());
		p.close();
	}
}
