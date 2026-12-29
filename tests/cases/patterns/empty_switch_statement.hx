class Main {
    static var n = 0;
    static function next() {
        n++;
        return true;
    }

    static function main() {
        switch next() {}
        Sys.println(n);
        var v:Int = switch next() { default: 42; };
        Sys.println(v);
    }
}
