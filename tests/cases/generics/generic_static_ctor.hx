class Token {
    public function new(s:String) Sys.println(s);
}

class Main {
    @:generic static function make<T:haxe.Constraints.Constructible<String -> Void>>(t:T) {
        static var made = new T("constructed");
        Sys.println(Type.getClassName(Type.getClass(made)));
    }

    static function main() {
        make(new Token("first"));
        make(new Token("second"));
    }
}
