const path=require('node:path')
const fs=require('node:fs')
const three=path.resolve(path.dirname(require.resolve('three')), '..')
fs.copyFileSync(path.join(three,'LICENSE'),path.join(__dirname,'public/three-license.txt'))
require('esbuild').buildSync({
  absWorkingDir:__dirname,entryPoints:['scene.js'],bundle:true,format:'esm',minify:true,
  target:'es2022',outfile:'public/circuit.js',legalComments:'inline',
  nodePaths:process.env.NODE_PATH?.split(path.delimiter) || []
})
