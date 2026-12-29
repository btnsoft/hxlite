class Main {
	static function main() {
		for (s in ["a::foreach::b", "::if::x::end::"]) try Sys.println(new haxe.Template(s).execute({})) catch (e) Sys.println(e.message);
		Sys.println(new haxe.Template("::iffy::x::end::").execute({fy: true}));
		Sys.println(new haxe.Template("::if(a)::x::else::z::end::").execute({a: false}));
	}
}
