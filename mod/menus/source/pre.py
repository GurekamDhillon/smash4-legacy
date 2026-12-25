import json
code=open('menus_v9.py').read();code=code[:code.index("with sync_playwright")];exec(code)
def page(b,f,scale=2560/1456):
    g=b.new_page(viewport={'width':W,'height':H},device_scale_factor=scale);g.set_content(f'<style>{CSS} body{{background:transparent!important}}</style><svg width="{W}" height="{H}" viewBox="0 0 {W} {H}">{f}</svg>');g.evaluate('document.fonts.ready');g.wait_for_timeout(500);g.evaluate(JS);return g
