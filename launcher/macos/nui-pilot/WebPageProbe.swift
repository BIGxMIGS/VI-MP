// Hidden diagnostic fixture; never opens a game, captures a display or uses the network.
import AppKit
import SwiftUI
import WebKit
import Foundation
@available(macOS 26.0,*)
struct FixtureProvider: URLSchemeHandler {
    func reply(for request: URLRequest) -> AsyncThrowingStream<URLSchemeTaskResult, any Error> {
        AsyncThrowingStream { result in
            guard let url=request.url, url.scheme=="vimppack", url.host=="vimp-derby",
                  url.query==nil, url.fragment==nil, request.httpMethod=="GET", url.path=="/html/index.html" else {
                result.finish(throwing:URLError(.resourceUnavailable));return
            }
            let bytes=Data("""
            <!doctype html><meta charset=utf-8><meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'">
            <style>html,body{background:transparent}aside{background:#ff4060}</style><aside>Derby fixture</aside>
            """.utf8)
            result.yield(.response(URLResponse(url:url,mimeType:"text/html",expectedContentLength:bytes.count,textEncodingName:"utf-8")))
            result.yield(.data(bytes)); result.finish()
        }
    }
}
@available(macOS 26.0,*)
@MainActor final class Bridge: NSObject, WKScriptMessageHandler {
    var message: String?
    func userContentController(_ userContentController: WKUserContentController,didReceive m: WKScriptMessage) {
        guard m.name=="probe", m.frameInfo.isMainFrame else{return}
        message=m.body as? String
    }
}
@main struct Probe {
    @MainActor static func main() async {
        guard #available(macOS 26.0,*) else {exit(2)}
        NSApplication.shared.setActivationPolicy(.prohibited)
        let bridge=Bridge()
        var config=WebPage.Configuration()
        config.websiteDataStore = .nonPersistent()
        config.urlSchemeHandlers[URLScheme("vimppack")!]=FixtureProvider()
        config.userContentController.add(bridge,name:"probe")
        config.userContentController.addUserScript(WKUserScript(source:"window.fixtureInjected = 'yes';",injectionTime:.atDocumentStart,forMainFrameOnly:true))
        let page=WebPage(configuration:config)
        let view=NSHostingView(rootView:WebView(page).webViewContentBackground(.hidden))
        view.frame=NSRect(x:0,y:0,width:500,height:300)
        view.layoutSubtreeIfNeeded()
        do {
            for try await _ in page.load(URL(string:"vimppack://vimp-derby/html/index.html")!) {}
            let result=try await page.callJavaScript("""
              window.webkit.messageHandlers.probe.postMessage('from fixture');
              return location.hostname + ' ' + document.querySelector('aside').textContent + ' ' + window.fixtureInjected;
              """)
            for _ in 0..<20 where bridge.message==nil {try? await Task.sleep(nanoseconds:50_000_000)}
            guard result as? String=="vimp-derby Derby fixture yes",bridge.message=="from fixture" else {
                print("FAIL: page fixture bridge");exit(1)
            }
            print("PASS: SwiftUI WebView .hidden compiles; public WebPage loads private scheme and supports injected script, JS command and native callback (no visual proof)")
            exit(0)
        } catch { print("FAIL: \(error)");exit(1) }
    }
}
