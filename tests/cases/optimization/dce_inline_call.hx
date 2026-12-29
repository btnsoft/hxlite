class Main {
    static function main() {
        var it = new IntIterator(1, 5);
        var d:Dynamic = it;
        trace(it.hasNext(), it.next(), d.hasNext != null, d.next != null);
    }
}
