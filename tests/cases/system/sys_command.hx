class Main {
	static function t(n:String, f:Void->Dynamic)
		trace(n, try Std.string(f()) catch (e) "ERR " + e.message);

	static function main() {
		Sys.print("first;");
		t("text", () -> Sys.command("echo out; exit 3"));
		t("arguments", () -> Sys.command("echo", ["a b", "$HOME", "it's", "", "*", "ü"]));
		t("no arguments", () -> Sys.command("true", []));
		t("path", () -> Sys.command("/bin/echo", ["x"]));
		t("missing", () -> Sys.command("hxl_no_such_command 2>/dev/null"));
		t("empty", () -> Sys.command(""));
		t("exit 255", () -> Sys.command("exit 255"));
		t("exit 256", () -> Sys.command("exit 256"));
		for (s in ["HUP", "INT", "KILL", "SEGV", "PIPE", "TERM"])
			t(s, () -> Sys.command("kill -" + s + " $$"));
		t("no end of line", () -> Sys.command("printf abc"));
		t("carriage return", () -> Sys.command("printf 'a\\r\\nb\\n'"));
		t("many lines", () -> Sys.command("i=0; while [ $i -lt 300 ]; do echo line $i; echo 0123456789 0123456789 >&2; i=$((i+1)); done 2>/dev/null"));
		var none:String = null;
		t("null", () -> Sys.command(none));
		t("null argument", () -> Sys.command("echo", ["a", none]));
		Sys.println("last");
	}
}
