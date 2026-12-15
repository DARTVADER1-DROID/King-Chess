import type { ReactNode } from "react";
import { Icon, type IconName } from "./icons.js";

type Variant = "primary" | "secondary" | "ghost" | "danger";

const VARIANTS: Record<Variant, string> = {
  primary: "bg-signal text-night hover:bg-[#f6c27a] disabled:bg-raised disabled:text-mute",
  secondary: "bg-raised text-ivory ring-1 ring-white/10 hover:bg-[#252e39] disabled:text-mute disabled:opacity-60",
  ghost: "text-mute hover:bg-white/5 hover:text-ivory disabled:opacity-50",
  danger: "text-danger ring-1 ring-danger/30 hover:bg-danger/10 disabled:opacity-50"
};

interface ButtonProps {
  children: ReactNode;
  onClick?: () => void;
  variant?: Variant;
  icon?: IconName;
  disabled?: boolean;
  type?: "button" | "submit";
  className?: string;
  title?: string;
}

export default function Button({ children, onClick, variant = "secondary", icon, disabled, type = "button", className = "", title }: ButtonProps) {
  return (
    <button
      type={type}
      onClick={onClick}
      disabled={disabled}
      title={title}
      className={`inline-flex h-11 items-center justify-center gap-2 rounded-lg px-4 text-sm font-medium transition active:scale-[.98] ${VARIANTS[variant]} ${className}`}
    >
      {icon && <Icon name={icon} className="size-4" />}
      {children}
    </button>
  );
}
