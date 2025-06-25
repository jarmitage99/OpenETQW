MUL		color, color, program.env[0];
MUL		color, color, light;
MUL		result.color.xyz, color, fragment.color;
# glare mask inside areas, env[59].x = glareBases.x
MOV		result.color.w, program.env[59].x;

END
