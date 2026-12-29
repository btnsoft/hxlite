class Main {
	static function t(n:String, f:Void->Dynamic)
		trace(n, try Std.string(f()) catch (e) "ERR " + e.message);

	static function both(k:String):Dynamic
		return [Sys.getEnv(k), Sys.environment()[k], "" + Sys.environment().exists(k)];

	static function main() {
		var none:String = null;
		t("unset", () -> both("HXL_TEST_T"));
		t("set", () -> { Sys.putEnv("HXL_TEST_T", "1 ü"); both("HXL_TEST_T"); });
		t("command", () -> Sys.command("echo \"[$HXL_TEST_T]\""));
		t("replace", () -> { Sys.putEnv("HXL_TEST_T", "a=b=c"); both("HXL_TEST_T"); });
		t("empty", () -> { Sys.putEnv("HXL_TEST_T", ""); both("HXL_TEST_T"); });
		t("remove", () -> { Sys.putEnv("HXL_TEST_T", null); both("HXL_TEST_T"); });
		t("remove again", () -> { Sys.putEnv("HXL_TEST_T", null); both("HXL_TEST_T"); });
		t("equals sign in the name", () -> { Sys.putEnv("HXL_TEST_A=B", "1"); both("HXL_TEST_A"); });
		t("remove such a name", () -> { Sys.putEnv("HXL_TEST_A=B", null); both("HXL_TEST_A"); });
		t("null name", () -> { Sys.putEnv(none, "1"); 0; });
		t("null get", () -> Sys.getEnv(none));
		t("a copy", () -> { var e = Sys.environment(); e["HXL_TEST_C"] = "x"; both("HXL_TEST_C"); });
		trace(Type.getClassName(Type.getClass(Sys.environment())), Sys.environment()["PATH"] == Sys.getEnv("PATH"));
	}
}
